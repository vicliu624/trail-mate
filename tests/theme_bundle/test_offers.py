"""Offers share the immutable payload and catalog with installed SD releases."""
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import theme_bundle as bundle
import theme_card as card
import theme_profiles as profiles
import theme_release as release


PROFILE = "tdeck_full"


class OfferTests(unittest.TestCase):
    def setUp(self):
        root = tempfile.TemporaryDirectory()
        self.addCleanup(root.cleanup)
        self.root = Path(root.name)
        self.sd = self.root / "sd"
        self.public = self.root / "public.pem"
        self.key = Ed25519PrivateKey.generate()
        self.public.write_bytes(self.key.public_key().public_bytes(
            serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))

    def package(self, version="1.0.0"):
        source = profiles.source(PROFILE, False)
        source.update(theme="ridge.test", version=version)
        path = self.root / "theme.json"
        path.write_text(json.dumps(source), encoding="utf-8")
        return release.pack_source(path, PROFILE, self.key, self.root)

    def run_command(self, op, archive=None, profile=PROFILE):
        args = ["theme_bundle.py", op, "--sd", str(self.sd), "--profile", profile]
        if archive:
            args += ["--archive", str(archive), "--public-key", str(self.public)]
        with patch.object(sys, "argv", args), contextlib.redirect_stdout(io.StringIO()) as out:
            bundle.main()
        return out.getvalue()

    def test_staged_windows_rename(self):
        archive = self.package()
        blocked = PermissionError("open handle")
        blocked.winerror = 5
        with patch.object(Path, "rename", side_effect=blocked) as publish, patch.object(card.time, "sleep"):
            with self.assertRaises(PermissionError):
                self.run_command("offer", archive)
        self.assertEqual(publish.call_count, 5)
        self.assertEqual(self.run_command("list"), "")
        with patch.object(Path, "rename", side_effect=PermissionError("denied")) as publish:
            with self.assertRaises(PermissionError):
                self.run_command("offer", archive)
        self.assertEqual(publish.call_count, 1)
        self.run_command("offer", archive)
        self.assertIn("ridge.test", self.run_command("list"))

    def test_offer_is_visible_but_cannot_be_activated(self):
        archive = self.package()
        with self.assertRaises(ValueError):
            self.run_command("offer", archive, "tab5_touch")
        self.assertFalse(self.sd.exists())
        self.run_command("offer", archive)
        self.assertEqual(self.run_command("list", profile="tab5_touch"), "")
        self.assertTrue(self.run_command("list").endswith(" available\n"))
        db = card.Card(self.sd, PROFILE)
        row, = db.rows
        self.assertTrue(row.offered)
        self.assertEqual((db.mode, db.serial), (0, 0))
        for op in ("activate", "activate-grid", "rollback", "offer"):
            with self.subTest(op=op), self.assertRaises(ValueError):
                self.run_command(op, archive)
        self.run_command("install", archive)
        self.assertTrue(self.run_command("list").endswith(" inactive\n"))
        after = card.Card(self.sd, PROFILE)
        self.assertFalse(after.rows[0].offered)
        self.assertEqual(row.reference, after.rows[0].reference)
        self.assertEqual(db.generation + 1, after.generation)
        self.run_command("activate", archive)
        self.assertTrue(self.run_command("list").endswith(" pending\n"))
        with self.assertRaises(ValueError):
            self.run_command("offer", archive)
        self.assertEqual(card.Card(self.sd, PROFILE).current, row.reference)

    def test_offer_repair_and_cleanup(self):
        archive = self.package()
        self.run_command("offer", archive)
        db = card.Card(self.sd, PROFILE)
        payload = db.rows[0].root(db)
        asset = payload / "assets/18-2.bin"
        original = asset.read_bytes()
        asset.write_bytes(original[:-1] + bytes([original[-1] ^ 1]))
        for op in ("install", "uninstall", "repair"):
            with self.subTest(op=op), self.assertRaises(ValueError):
                self.run_command(op, archive)
        asset.unlink()
        with self.assertRaises(ValueError):
            self.run_command("install", archive)
        self.run_command("repair", archive)
        self.assertEqual(asset.read_bytes(), original)
        self.assertTrue(card.Card(self.sd, PROFILE).rows[0].offered)
        self.run_command("uninstall", archive)
        self.assertFalse(payload.exists())
        self.assertEqual(card.Card(self.sd, PROFILE).rows, [])

    def test_offers_and_installed_versions_share_the_catalog(self):
        first, second = self.package(), self.package("2.0.0")
        self.run_command("install", first)
        self.run_command("activate", first)
        db = card.Card(self.sd, PROFILE)
        self.run_command("offer", second)
        offered = card.Card(self.sd, PROFILE)
        self.assertEqual([r.offered for r in offered.rows], [False, True])
        self.assertEqual((db.current, db.serial), (offered.current, offered.serial))
        self.run_command("update", second)
        updated = card.Card(self.sd, PROFILE)
        self.assertEqual([r.offered for r in updated.rows], [False, False])
        self.assertEqual((db.current, db.serial), (updated.current, updated.serial))

    def test_catalog_retirement_requires_a_surviving_snapshot(self):
        archive = self.package()
        self.run_command("offer", archive)
        db = card.Card(self.sd, PROFILE)
        other = "b" if db.slot == "a" else "a"
        (db.index / ("theme-index." + other)).write_bytes(b"\0")
        self.assertEqual(card.Card(self.sd, PROFILE).rows, db.rows)
        (db.index / ("theme-index." + db.slot)).write_bytes(b"\0")
        with self.assertRaises(ValueError):
            card.Card(self.sd, PROFILE)

    def test_unknown_flag_combinations_are_rejected(self):
        archive = self.package()
        self.run_command("offer", archive)
        raw = card.Card(self.sd, PROFILE).rows[0].raw
        fields = list(bundle.ENTRY.unpack(raw[:-4]))
        for flags in (0, 2, 4, 5, 7, 0x8000):
            fields[6] = flags
            with self.subTest(flags=flags), self.assertRaises(ValueError):
                card.Record.parse(bundle.with_crc(bundle.ENTRY.pack(*fields)), PROFILE)


if __name__ == "__main__":
    unittest.main()
