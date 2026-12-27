"""Exercise signed, versioned themes on a shared card using ephemeral keys."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import theme_bundle as bundle
import theme_card as card
import theme_profiles as profiles
import theme_release as release


# The index, state, signed receipt and firmware use this exact wire order.
PROFILES = (
    "tdeck_full",
    "twatch_compact",
    "pager_compact_sx1262",
    "pager_compact_lr1121",
    "tdeck_pro_240x320_pcm512a",
    "tdeck_pro_240x320_a7682e",
    "tab5_touch",
    "p4_tft_touch",
    "p4_amoled_touch",
)
DECK = PROFILES[0]
NAME = "ridge.night"


def contents(root):
    return {file.relative_to(root): hashlib.sha256(file.read_bytes()).digest()
            for file in root.rglob("*") if file.is_file()}


def changed(data):
    return data[:-1] + bytes([data[-1] ^ 1])


class LibraryTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.sd = self.root / "sd"
        self.key = Ed25519PrivateKey.generate()
        self.public = self.root / "key.pem"
        self.public.write_bytes(self.key.public_key().public_bytes(
            serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))

    def archive(self, profile=DECK, version="1.0.0", identity=NAME, *, key=None, accent=None):
        source = profiles.source(profile, True)
        source.update(theme=identity, version=version)
        if accent:
            source["palette"]["accent"] = accent
        branch = Path(tempfile.mkdtemp(dir=self.root))
        path = branch / "source.json"
        path.write_text(json.dumps(source), encoding="utf-8")
        return release.pack_source(path, profile, key or self.key, branch)

    def apply(self, archive, operation="install", profile=DECK):
        return bundle.verify_bundle(archive, profile, self.public, self.sd, operation=operation)

    def confirm_boot(self):
        # Emulate the firmware's successful first frame after an offline selection.
        db = card.Card(self.sd, DECK)
        self.assertEqual(db.phase, card.PENDING)
        raw = card.STATE.pack(b"TMTS", 2, db.number, db.mode, db.previous_mode,
                              db.serial + 1, db.current, db.previous, card.COMMITTED, 0, 0, 0)
        db.commit("state", db.state_slot, bundle.with_crc(raw))

    def test_nine_targets_share_one_card(self):
        self.assertEqual(tuple(bundle.PROFILES), PROFILES)
        directories = set()
        archives = {}
        for number, profile in enumerate(PROFILES, 1):
            with self.subTest(profile=profile):
                package = archives[profile] = self.archive(profile)
                self.apply(package, profile=profile)
                db = card.Card(self.sd, profile)
                self.assertEqual(db.index, self.sd / bundle.PACKS / "index" / profile)
                self.assertEqual(db.number, number)
                self.assertEqual(db.capacity, 8 if number <= 6 else 16)
                self.assertEqual((db.mode, db.serial), (0, 0))
                row, = db.rows
                root = row.root(db)
                directories.add(root)
                self.assertEqual(row.archive, hashlib.sha256(package.read_bytes()).digest())
                receipt = (root / release.RECEIPT).read_bytes()
                self.assertEqual(release.AUTH.unpack(receipt[:256])[2], number)
                self.apply(package, "activate-grid" if number % 2 else "activate", profile)
        self.assertEqual(len(directories), 9)

        # Even boards sharing the same geometry and palette are not interchangeable.
        before = contents(self.sd)
        for source, archive in archives.items():
            for target in PROFILES:
                if source == target:
                    continue
                with self.subTest(source=source, target=target), self.assertRaises(ValueError):
                    self.apply(archive, profile=target)
        self.assertEqual(contents(self.sd), before)

        self.apply(archives[DECK], "uninstall")
        self.assertEqual(card.Card(self.sd, DECK).rows, [])
        for number, profile in enumerate(PROFILES[1:], 2):
            with self.subTest(survivor=profile):
                db = card.Card(self.sd, profile)
                row, = db.rows
                self.assertEqual((db.mode, db.serial, db.current, db.phase),
                                 (2 if number % 2 else 1, 1, row.reference, card.PENDING))
                self.assertTrue((row.root(db) / release.RECEIPT).is_file())

    def test_external_source_and_assets_survive_branch_change(self):
        source = profiles.source(DECK, True)
        source.update(theme="ridge.other", version="12.3.19")
        source["palette"]["accent"] = "#F4C457"
        path = self.root / "author.json"
        path.write_text(json.dumps(source), encoding="utf-8")
        images = self.root / "images"
        images.mkdir()
        icon = changed(dict(bundle._assets(True))["assets/1.bin"])
        (images / "1.bin").write_bytes(icon)
        package = release.pack_source(path, DECK, self.key, self.root, images)
        path.unlink()
        (images / "1.bin").unlink()

        # A consumer of the same SDK need not have the publisher's theme sources.
        with patch.object(profiles, "ROOT", self.root / "different-checkout"), \
                patch.object(release.assets, "_source", side_effect=AssertionError("read local icon")), \
                patch.object(bundle, "files", side_effect=AssertionError("rebuilt local theme")):
            self.apply(package)
            self.apply(package, "activate")
        db = card.Card(self.sd, DECK)
        row, = db.rows
        self.assertEqual((row.identity, row.version), ("ridge.other", "12.3.19"))
        self.assertEqual(db.current, row.reference)
        self.assertEqual((row.root(db) / "assets/1.bin").read_bytes(), icon)
        self.assertEqual((row.root(db) / "theme.tmb").read_bytes(),
                         profiles.compile_profile(DECK, True, source, external=True))

    def test_independent_versions_and_committed_rollback(self):
        first = self.archive(version="1.9.0")
        second = self.archive(version="1.10.0", accent="#00FF91")
        other = self.archive(identity="range.blue")
        with self.assertRaises(ValueError):
            self.apply(first, "update")
        self.apply(first)
        self.apply(first, "activate-grid")
        self.confirm_boot()
        self.apply(other)
        self.apply(second, "update")
        db = card.Card(self.sd, DECK)
        old, unrelated, new = db.rows
        self.assertEqual((db.current, db.mode), (old.reference, 2))
        self.assertNotEqual(old.root(db), new.root(db))
        self.assertNotEqual((old.root(db) / release.RECEIPT).read_bytes(),
                            (new.root(db) / release.RECEIPT).read_bytes())
        self.apply(second, "activate")
        self.apply(second, "activate-grid")
        db = card.Card(self.sd, DECK)
        self.assertEqual((db.previous, db.previous_mode, db.phase),
                         (old.reference, 2, card.PENDING))
        before = contents(self.sd)
        for package, operation in ((first, "update"), (first, "uninstall"), (other, "rollback")):
            with self.assertRaises(ValueError):
                self.apply(package, operation)
        self.assertEqual(contents(self.sd), before)
        self.confirm_boot()
        self.apply(first, "rollback")
        db = card.Card(self.sd, DECK)
        self.assertEqual((db.current, db.mode, db.previous), (old.reference, 2, new.reference))
        self.apply(other, "uninstall")
        self.assertFalse(unrelated.root(db).exists())
        self.assertTrue(old.root(db).exists() and new.root(db).exists())

    def test_same_version_cannot_be_replaced_or_repaired_from_other_branch(self):
        original = self.archive()
        self.apply(original)
        self.apply(original, "activate")
        before = contents(self.sd)
        with self.assertRaises(ValueError):
            self.apply(original)
        replacement = self.archive(accent="#BCAA88")
        for operation in ("install", "repair", "update", "activate", "uninstall"):
            with self.subTest(operation=operation), self.assertRaises(ValueError):
                self.apply(replacement, operation)
        self.assertEqual(contents(self.sd), before)

    def test_invalid_signed_packages_leave_existing_selection_untouched(self):
        archive = self.archive()
        self.apply(archive)
        self.apply(archive, "activate")
        before = contents(self.sd)
        other_key = Ed25519PrivateKey.generate()
        with self.assertRaisesRegex(ValueError, "signature"):
            self.apply(self.archive(version="2.0.0", key=other_key))
        candidate = self.archive(version="2.1.0")
        identity, _, data, raw = release.load(candidate, DECK, self.key.public_key())

        def repackage(overrides):
            members = bundle._members({**data, **overrides}, identity)
            members[bundle.SIGNATURE] = self.key.sign(members[bundle.MANIFEST])
            return bundle._zip(members)

        # The outer manifest has a valid signature. The embedded receipt,
        # asset table or layout directory must still be checked independently.
        bad_layout = bytearray(data["theme.tmb"])
        bad_layout[80] = 0
        malformed = {
            "empty": b"",
            "oversize": bytes(bundle.ARCHIVE_LIMIT + 1),
            "cut": raw[:-20],
            "trailing": raw + b"extra",
            "receipt": repackage({release.RECEIPT: changed(data[release.RECEIPT])}),
            "short receipt": repackage({release.RECEIPT: data[release.RECEIPT][:-1]}),
            "directory": repackage({"theme.tmb": bytes(bad_layout)}),
            "image": repackage({"assets/1.bin": changed(data["assets/1.bin"])}),
            "unexpected member": repackage({"unlisted.bin": b"no"}),
        }
        for reason, payload in malformed.items():
            candidate.write_bytes(payload)
            with self.subTest(reason=reason), self.assertRaises(ValueError):
                self.apply(candidate)
        self.assertEqual(contents(self.sd), before)

    def test_space_guard_preserves_current_release_and_foreign_files(self):
        first, second = self.archive(), self.archive(version="1.0.1")
        self.apply(first)
        self.apply(first, "activate")
        db = card.Card(self.sd, DECK)
        (db.index / "installed.json").write_bytes(b"unrelated")
        before = contents(self.sd)
        with patch.object(card.shutil, "disk_usage", return_value=SimpleNamespace(free=256 * 1024)), \
                self.assertRaisesRegex(ValueError, "free space"):
            self.apply(second, "update")
        self.assertEqual(contents(self.sd), before)
        self.assertFalse(list(db.stage.iterdir()))

    def test_index_and_state_torn_writes_and_corrupt_slots(self):
        first, second = self.archive(), self.archive(version="1.0.1")
        self.apply(first)
        self.apply(first, "activate")
        old = card.Card(self.sd, DECK)
        self.apply(second, "update")
        self.apply(second, "activate-grid")
        new = card.Card(self.sd, DECK)
        for kind, cut in (("index", 40), ("state", 12)):
            with self.subTest(kind=kind):
                a, b = (new.index / f"theme-{kind}.{slot}" for slot in "ab")
                first_raw, second_raw = a.read_bytes(), b.read_bytes()
                b.write_bytes(second_raw[:cut])
                db = card.Card(self.sd, DECK)
                if kind == "index":
                    self.assertEqual(db.rows, old.rows)
                else:
                    self.assertEqual((db.current, db.mode), (old.current, old.mode))
                a.write_bytes(first_raw[:cut])
                with self.assertRaises(ValueError):
                    card.Card(self.sd, DECK)
                a.write_bytes(first_raw)
                # A complete, unidentified or corrupt file must never be overwritten.
                for bad in (b"unknown", changed(second_raw)):
                    b.write_bytes(bad)
                    before = contents(self.sd)
                    with self.assertRaises(ValueError):
                        self.apply(first, "activate")
                    self.assertEqual(contents(self.sd), before)
                b.write_bytes(second_raw)
                self.assertEqual(card.Card(self.sd, DECK).current, new.current)

    def test_equal_generation_conflicts_are_not_resolved_by_slot_order(self):
        archive = self.archive()
        self.apply(archive)
        self.apply(archive, "activate")
        db = card.Card(self.sd, DECK)
        state = card.STATE.pack(b"TMTS", 2, db.number, 0, 0, db.serial,
                                card.ZERO, card.ZERO, card.COMMITTED, 0, 0, 0)
        for kind, conflict in (("index", card.snapshot(db.capacity, [], db.generation)),
                               ("state", bundle.with_crc(state))):
            slot = db.index / f"theme-{kind}.b"
            slot.write_bytes(conflict)
            with self.subTest(kind=kind), self.assertRaisesRegex(ValueError, "Conflicting"):
                card.Card(self.sd, DECK)
            slot.unlink()

    def test_catalog_capacity_is_per_profile(self):
        for profile, capacity in ((DECK, 8), ("p4_amoled_touch", 16)):
            with self.subTest(profile=profile):
                for index in range(capacity):
                    package = self.archive(profile, version=f"1.0.{index}")
                    self.apply(package, profile=profile)
                db = card.Card(self.sd, profile)
                self.assertEqual(len(db.rows), capacity)
                self.assertEqual(db.generation, capacity)
                before = contents(self.sd)
                next_package = self.archive(profile, version=f"1.0.{capacity}")
                with self.assertRaisesRegex(ValueError, "Index full"):
                    self.apply(next_package, "update", profile)
                self.assertEqual(contents(self.sd), before)
                self.apply(package, "uninstall", profile)
                self.apply(next_package, "update", profile)
                rows = card.Card(self.sd, profile).rows
                self.assertEqual(len(rows), capacity)
                self.assertEqual(rows[-1].version, f"1.0.{capacity}")


if __name__ == "__main__":
    unittest.main()
