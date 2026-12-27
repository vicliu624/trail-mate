"""Exercise the exact release and development paths using ephemeral keys."""
import hashlib
import io
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile
import zlib

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import theme_assets as assets
import theme_bundle as bundle


def digest(blob):
    return hashlib.sha256(blob).digest()


class BundleTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.out = Path(tmp.name)
        key = Ed25519PrivateKey.generate()
        self.public = self.out / "public.pem"
        self.public.write_bytes(key.public_key().public_bytes(
            serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))
        private = self.out / "private.pem"
        private.write_bytes(key.private_bytes(
            serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
            serialization.NoEncryption()))
        self.key = bundle._key(private, True)
        self.profile = "tdeck_full"

    def _sign(self):
        bundle._assemble(self.out, self.profile, self.key)
        return next((self.out / self.profile).glob("*.tmt"))

    def test_nine_fixtures(self):
        self.assertEqual(len(bundle.PROFILES), 9)
        for n, profile in enumerate(bundle.PROFILES, 1):
            with self.subTest(profile=profile):
                bundle._assemble(self.out, profile, None)
                root = self.out / profile
                archive = next(root.glob("*.unsigned.fixture")).read_bytes()
                self.assertLess(len(archive), 512 * 1024)
                self.assertFalse(list(root.glob("*.tmt")))
                pins = dict(line.split("=") for line in (root / "pins.txt").read_text().splitlines())
                factory = root / "ffat/trailmate/factory"
                default = factory / "themes/builtin.default"
                header = (factory / "factory-theme.header").read_bytes()
                self.assertEqual(len(header), 256)
                self.assertEqual(header[:4], b"TMFH")
                self.assertEqual(header[236:252], bytes(16))
                self.assertEqual(header[252:], struct.pack("<I", zlib.crc32(header[:252])))
                for offset, filename in zip((76, 108, 140, 172), bundle.CORE):
                    self.assertEqual(header[offset:offset+32], digest((default / filename).read_bytes()))
                packs = root / "sd/trailmate/packs"
                term = packs / "themes/trailmate.term/versions" / f"{bundle.VERSION}-{digest(archive).hex()[:8]}"
                index = (packs / "index/theme-index.a").read_bytes()
                self.assertEqual(len(index), 288)
                self.assertEqual(index[:4], b"TMIX")
                self.assertEqual(struct.unpack_from("<HHHHHHQ", index, 4),
                                 (1, 0, 256, 8 if n <= 6 else 16, 1, 0, 1))
                self.assertEqual(struct.unpack_from("<II", index, 24),
                                 (zlib.crc32(index[32:]), zlib.crc32(index[:28])))
                self.assertEqual(index[32:80].rstrip(b"\0"), b"trailmate.term")
                self.assertEqual(index[80:104].rstrip(b"\0"), bundle.VERSION.encode())
                self.assertEqual(index[104:136], digest(archive))
                self.assertEqual(index[136:168], digest((term / "theme.tmb").read_bytes()))
                self.assertEqual(index[168:200], digest((term / "assets.index").read_bytes()))
                self.assertEqual(struct.unpack_from("<HH", index, 200), (n, 0x8000))
                self.assertEqual(index[216:248], header[20:52])
                self.assertEqual(index[284:], struct.pack("<I", zlib.crc32(index[32:284])))
                self.assertFalse(list((packs / "index").glob("theme-state.*")))
                for label, data in (
                    ("archive", archive), ("index", index), ("factory_header", header),
                    ("default_assets", (default / "assets.index").read_bytes()),
                    ("term_assets", (term / "assets.index").read_bytes()),
                    ("default_tmb", (default / "theme.tmb").read_bytes()),
                    ("term_tmb", (term / "theme.tmb").read_bytes()),
                ):
                    self.assertEqual(pins[label], digest(data).hex())

    def test_signed_reproducible_and_install_inactive(self):
        archive = self._sign()
        root = self.out / self.profile
        bundle._assemble(self.out / "repeat", self.profile, self.key)
        other = self.out / "repeat" / self.profile
        self.assertEqual((other / archive.name).read_bytes(), archive.read_bytes())
        self.assertEqual((other / "pins.txt").read_bytes(), (root / "pins.txt").read_bytes())
        bundle.verify_factory(root / "ffat", self.profile, self.public)
        target = self.out / "target"
        bundle.verify_bundle(archive, self.profile, self.public, target)
        index = target / "trailmate/packs/index" / self.profile / "theme-index.a"
        snapshot = index.read_bytes()
        self.assertEqual(snapshot[202:204], b"\x01\x00")
        self.assertEqual(snapshot, (root / "sd/trailmate/packs/index" / self.profile / "theme-index.a").read_bytes())
        with self.assertRaises(ValueError):
            bundle.verify_bundle(archive, self.profile, self.public, target)
        self.assertEqual(index.read_bytes(), snapshot)
        self.assertFalse(list(index.parent.glob("theme-state*")))
        (root / "ffat" / assets.FACTORY_THEME / "assets.bin").write_bytes(b"corrupt")
        with self.assertRaises(ValueError):
            bundle.verify_factory(root / "ffat", self.profile, self.public)

    def test_reject_bad_archives_before_install(self):
        archive = self._sign()
        original = archive.read_bytes()
        fixture = self.out / "fixtures"
        bundle._assemble(fixture, self.profile, None)
        unsigned = next((fixture / self.profile).glob("*.fixture")).read_bytes()
        target = self.out / "target"
        with self.assertRaises(ValueError):
            bundle.verify_bundle(archive, "p4_tft_touch", self.public, target)
        modified = io.BytesIO(original)
        with zipfile.ZipFile(modified, "a") as payload:
            payload.writestr("../escape", b"invalid")
        altered = original.replace(b"kind=package", b"kind=xxxxxxx")
        self.assertNotEqual(altered, original)
        for bad in (unsigned, b"PK", original[:-10], original + b"!", modified.getvalue(),
                    altered, bytes(524289)):
            archive.write_bytes(bad)
            with self.assertRaises(ValueError):
                bundle.verify_bundle(archive, self.profile, self.public, target)
            self.assertFalse(target.exists())
        archive.write_bytes(original)
        wrong = self.out / "wrong.pem"
        wrong.write_bytes(Ed25519PrivateKey.generate().public_key().public_bytes(
            serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))
        with self.assertRaises(ValueError):
            bundle.verify_bundle(archive, self.profile, wrong, target)
        self.assertFalse(target.exists())

    def test_offline_restore_and_uninstall(self):
        archive = self._sign()
        sd = self.out / "target"
        packs = sd / bundle.PACKS
        args = (archive, self.profile, self.public, sd)
        bundle.verify_bundle(*args)
        index = packs / "index" / self.profile
        db = (index / "theme-index.a").read_bytes()
        unrelated = index / "installed.json"
        unrelated.write_bytes(b"preserve")
        version = next((packs / "themes/trailmate.term/versions").iterdir())
        other = version.parent / "0.9.0-12345678"
        other.mkdir()
        (other / "other.bin").write_bytes(b"preserve")
        for slot, generation, active in (("a", 5, 0), ("b", 6, 2)):
            state = bundle.card.STATE.pack(b"TMTS", 2, 1, active, 0, generation,
                                           digest(db[32:200]) if active else bytes(32),
                                           bytes(32), 0, 0, 0, 0)
            (index / f"theme-state.{slot}").write_bytes(bundle.with_crc(state))

        # Simulate a cut after committing Default, while the index still
        # authenticates exactly which files may be repaired.
        original = Path.unlink

        def interrupt(path, *args, **kwargs):
            if path.parent == version / "assets":
                raise OSError("simulated interruption")
            return original(path, *args, **kwargs)

        with patch.object(Path, "unlink", interrupt), self.assertRaisesRegex(OSError, "simulated"):
            bundle.verify_bundle(*args, operation="uninstall")
        latest = (index / "theme-state.a").read_bytes()
        self.assertEqual(latest[6], 0)
        self.assertEqual(int.from_bytes(latest[8:12], "little"), 7)
        self.assertEqual((index / "theme-index.a").read_bytes(), db)
        bundle.verify_bundle(*args, operation="repair")
        self.assertEqual((index / "theme-index.a").read_bytes(), db)
        self.assertEqual(bundle.card.Card(sd, self.profile).current, bytes(32))
        assets.verify_assets(version, True)
        bundle.verify_bundle(*args, operation="uninstall")
        self.assertFalse(version.exists())
        self.assertEqual(bundle.card.Card(sd, self.profile).rows, [])
        for slot in "ab":
            raw = (index / f"theme-index.{slot}").read_bytes()
            self.assertEqual(bundle.card.parse_index(raw, 8, self.profile)[1], [])
        self.assertEqual(unrelated.read_bytes(), b"preserve")
        self.assertEqual((other / "other.bin").read_bytes(), b"preserve")
        bundle.verify_bundle(*args)
        self.assertEqual(bundle.card.Card(sd, self.profile).current, bytes(32))

    def test_repair_retains_foreign_data(self):
        archive = self._sign()
        sd = self.out / "target"
        packs = sd / bundle.PACKS
        args = (archive, self.profile, self.public, sd)
        bundle.verify_bundle(*args)
        index = packs / "index" / self.profile / "theme-index.a"
        db = index.read_bytes()
        version = next((packs / "themes/trailmate.term/versions").iterdir())
        # A signed but not yet indexed tree is recoverable.
        index.unlink()
        bundle.verify_bundle(*args, operation="repair")
        self.assertEqual(index.read_bytes(), db)
        index.write_bytes(db[:150])
        (version / "assets/4.bin").unlink()
        bundle.verify_bundle(*args, operation="repair")
        self.assertEqual(index.read_bytes(), db)
        assets.verify_assets(version, True)
        for item in (index.parent / "theme-state.a", index.parent / "theme-index.b",
                     version / "extras.bin", version / "assets/3.bin"):
            item.write_bytes(b"foreign")
            for command in ("repair", "uninstall"):
                with self.assertRaises(ValueError):
                    bundle.verify_bundle(*args, operation=command)
            self.assertEqual(index.read_bytes(), db)
            self.assertEqual(item.read_bytes(), b"foreign")
            item.unlink()

    @unittest.skipUnless(os.getenv("IDF_PATH"), "Set IDF_PATH and use ESP-IDF's Python")
    def test_whole_signed_factory_tree(self):
        self._sign()
        assets.build_ffat_image(self.out / self.profile / "ffat", self.out / "factory.bin",
                                Path(os.environ["IDF_PATH"]))
        self.assertEqual((self.out / "factory.bin").stat().st_size, 4063232)


if __name__ == "__main__":
    unittest.main()
