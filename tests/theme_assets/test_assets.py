"""Independent wire-format, coverage, corruption and FFat tests."""
import hashlib
import os
import re
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import theme_assets as assets


class AssetTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.factory = self.root / "stage" / assets.FACTORY_THEME
        assets.export_assets(self.factory, False)

    def test_all_assets_both_themes(self):
        term = self.root / "term"
        assets.export_assets(term, True)
        packed = (self.factory / "assets.bin").read_bytes()
        self.assertLessEqual(len(packed), 65536)
        self.assertFalse((self.factory / "assets").exists())
        originals = assets.unpack_factory(packed)
        self.assertEqual(set(assets.SOURCES.glob("*.c")), {
            assets.SOURCES / (assets.SOURCE_STEMS.get(name, name) + ".c")
            for name in assets.ASSET_NAMES
        })
        for directory, expected in (
            (self.factory, "ca306b9b4c1d7d6055db8feef37d655c9c346dec8c2e75a11b95ae3839913443"),
            (term, "ab37e56b71b0dabfabbcbc8df5fc71af8f6ff563d00b1764b706d3ee2ebff4b2"),
        ):
            assets.verify_assets(directory)
            index = (directory / "assets.index").read_bytes()
            self.assertEqual(hashlib.sha256(index).hexdigest(), expected)
            self.assertEqual(len(index), 1936)
            self.assertEqual(struct.unpack("<4sHHHHI", index[:16]),
                             (b"TMAI", 1, 16, 48, 40, zlib.crc32(index[16:])))
            for key, row in enumerate(struct.iter_unpack("<HHHHII32s", index[16:]), 1):
                n, width, height, stride, size, crc, digest = row
                self.assertEqual(n, key)
                path = directory / f"assets/{key}.bin"
                raw = originals[key - 1] if directory == self.factory else path.read_bytes()
                self.assertEqual((size, crc, digest), (len(raw), zlib.crc32(raw), hashlib.sha256(raw).digest()))
                self.assertEqual(size, 12 + 3 * width * height)
                self.assertEqual(stride, 2 * width)
                self.assertEqual(raw[:12], struct.pack("<BBHHHHH", 25, 20, 0, width, height, stride, 0))
                if directory == self.factory:
                    name = assets.ASSET_NAMES[key - 1]
                    source = (assets.SOURCES / (assets.SOURCE_STEMS.get(name, name) + ".c")).read_text()
                    data = bytes(int(value, 16) for value in re.findall(r"0x[\da-fA-F]{2}", source))
                    self.assertEqual(raw[12:], data[:width * height * 3])
                else:
                    self.assertLessEqual(size, 16384)
                    default = originals[key - 1]
                    self.assertNotEqual(raw, default)
                    if key == 18:
                        self.assertEqual((width, height), (90, 59))
                    else:
                        self.assertEqual(raw[-width * height:], default[-width * height:])

    def test_reject_invalid_files(self):
        for item in ("assets.index", "assets.bin"):
            path = self.factory / item
            original = path.read_bytes()
            for invalid in (original[:-1], original + b"\0", bytes(len(original)),
                            original[:-1] + bytes([original[-1] ^ 1])):
                path.write_bytes(invalid)
                with self.assertRaises(ValueError):
                    assets.verify_assets(self.factory)
            path.write_bytes(original)
        (self.factory / "assets").mkdir()
        (self.factory / "assets/41.bin").touch()
        with self.assertRaises(ValueError):
            assets.verify_assets(self.factory)
        term = self.root / "term"
        assets.export_assets(term, True)
        for item in ("assets.index", "assets/2.bin", "assets/40.bin"):
            path = term / item
            original = path.read_bytes()
            for invalid in (original[:-1], original + b"\0", bytes(len(original)),
                            original[:-1] + bytes([original[-1] ^ 1])):
                path.write_bytes(invalid)
                with self.assertRaises(ValueError):
                    assets.verify_assets(term, True)
            path.write_bytes(original)
        with self.assertRaises(ValueError):
            assets.verify_assets(term, False)

    def test_bad_pack_directory_and_backreferences(self):
        raw = (self.factory / "assets.bin").read_bytes()
        logo = struct.unpack_from("<I", raw, 8 + 17 * 4)[0]
        for offset in (0, 4, 6, 8, 12, 168, 172, logo + 12, logo + 14, logo + 652):
            changed = bytearray(raw)
            changed[offset:offset + 2] = b"\xff\xff"
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                assets.unpack_factory(changed)
        for invalid in (b"", b"\x00", b"\x80\x00", b"\x00A\x80\x01",
                        b"\x00A\xff\x00", b"\x00A\x80\x00\x00X"):
            with self.subTest(data=invalid), self.assertRaises(ValueError):
                assets._unpack_stream(invalid, 4)
        for sample in (b"\0" * 386, b"x" * 130, bytes(range(256)) * 2, b"\xff",
                       b"1" * 131, bytes(range(128))):
            self.assertEqual(assets._unpack_stream(assets._pack_stream(sample), len(sample)), sample)

    @unittest.skipUnless(sys.platform.startswith("linux"), "Linux ASan/UBSan host fixture")
    def test_packed_reader(self):
        exe = self.root / "test_packed"
        raw = self.factory / "raw"
        raw.mkdir()
        for key, name in enumerate(assets.ASSET_NAMES, 1):
            w, h, pixels = assets._source(name)
            (raw / f"{key}.bin").write_bytes(assets._header(w, h) + pixels)
        subprocess.run([
            os.environ.get("CXX", "g++"), "-std=c++17", "-Wall", "-Wextra", "-Werror",
            "-fno-omit-frame-pointer", "-fsanitize=address,undefined", "-fno-pie",
            "-no-pie", "-Imodules/ui_shared/include", "tests/theme_assets/test_packed.cpp",
            "-o", str(exe),
        ], cwd=assets.ROOT, check=True)
        subprocess.run([str(exe)], cwd=self.factory, check=True)

    @unittest.skipUnless(os.getenv("IDF_PATH"), "Set IDF_PATH and use ESP-IDF's Python")
    def test_factory_round_trip(self):
        (self.factory / "theme.tmb").write_bytes(b"TMTB" * 2000)
        (self.factory.parent.parent / "factory-theme.header").write_bytes(b"TMFH")
        target = self.root / "ffat.bin"
        assets.build_ffat_image(self.root / "stage", target, Path(os.environ["IDF_PATH"]))
        self.assertEqual(target.stat().st_size, 0x3E0000)


if __name__ == "__main__":
    unittest.main()
