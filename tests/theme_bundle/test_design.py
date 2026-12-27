"""Compile, inspect, sign and install TMD1 without retaining any signing credentials."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from scripts import theme_bundle as bundle, theme_card as card, theme_profiles as profiles
from scripts import theme_release as release, theme_sdk as sdk


DECK = "tdeck_full"
COLOR_PROFILES = [1, 3, 4, 7, 8, 9]
HERO = bytes.fromhex("191400004000400080000000") + b"\x1f\x00" * 4096 + b"\xff" * 4096


def design_source(profile=DECK):
    source = profiles.source(profile, True)
    source.pop("appearance")
    source.update(theme="sample.field", version="1.0.0", design={
        "colors": {"extra1": "#191850", "extra2": "#FFFFFF"},
        "surfaces": {"panel": {"fill": "extra1", "ink": "extra2", "stroke": "accent",
                               "radius": 12, "width": 2, "sides": 15}},
        "launcher": {"panel": "right", "percent": 36, "art": "hero", "orientation": "row",
                     "padding": 3, "decoration": "brackets", "meter": True,
                     "dashboard": "hide", "icon": 32},
        "alternate_launcher": {"panel": "left", "art": "icon", "orientation": "column",
                               "decoration": "book", "meter": False},
        "chat": {"padding_x": 8, "padding_y": 2, "gap": 5, "shape": "tail", "meta": "above",
                 "align": "right", "sender": "inverted", "avatar": "initial", "width": 76},
    })
    return source


class DesignTests(unittest.TestCase):
    def test_profile_matrix_and_legacy(self):
        caps = json.loads(sdk.sdk_files()["capabilities.json"])["design"]
        self.assertEqual(caps["supported_profile_ids"], COLOR_PROFILES)
        for number, profile in enumerate(profiles.PROFILES, 1):
            with self.subTest(profile=profile):
                classic = profiles.source(profile, True)
                self.assertEqual(classic["appearance"], "console")
                legacy = profiles.compile_profile(profile, True, classic, external=True)
                self.assertEqual(legacy[4], 2)
                self.assertEqual(legacy, profiles.records(profile)[1])
                release.validate_layout(profile, legacy)
                source = design_source(profile)
                if number not in COLOR_PROFILES:
                    with self.assertRaises(ValueError):
                        profiles.compile_profile(profile, True, source, external=True)
                    continue
                wire = profiles.compile_profile(profile, True, source, external=True)
                release.validate_layout(profile, wire)
                self.assertEqual(wire[:8], b"TMTB\x03" + bytes([number, 1, 0]))
                self.assertEqual(int.from_bytes(wire[42:44], "little"), len(wire))
                self.assertEqual(wire[80:-110], legacy[80:])
                ext = wire[-110:]
                self.assertEqual(ext[:11], b"TMD1\x00\x19\x18\x50\xff\xff\xff")
                self.assertEqual(ext[17:23], bytes([10, 11, 6, 12, 2, 15]))
                self.assertEqual(ext[83:92], bytes([8, 2, 5, 2, 1, 2, 1, 1, 76]))
                self.assertEqual(ext[92:101], bytes([2, 36, 3, 1, 3, 1, 1, 1, 32]))
                self.assertEqual(ext[101:], bytes([1, 36, 1, 2, 3, 2, 0, 1, 32]))

    def test_native_all_profiles(self):
        for profile in profiles.PROFILES:
            with self.subTest(profile=profile):
                source = profiles.source(profile, False)
                original = profiles.compile_profile(profile, False, source)
                self.assertEqual(source["appearance"], "native")
                source.update(theme="paper.orbit", version="3.1.0")
                native = profiles.compile_profile(profile, True, source, external=True)
                self.assertEqual(native[4], 3)
                self.assertEqual(native[5:76], original[5:76])
                self.assertEqual(native[80:], original[80:])
                self.assertEqual(release.validate_layout(profile, native), "native")
                source["layouts"] = profiles.source(profile, True)["layouts"]
                changed = profiles.compile_profile(profile, True, source, external=True)
                self.assertNotEqual(changed[80:], original[80:])
                self.assertEqual(release.validate_layout(profile, changed), "native")

    def test_appearance_is_explicit(self):
        original = profiles.source(DECK, True)
        original.pop("appearance")
        legacy = profiles.compile_profile(DECK, True, original, external=True)
        original["appearance"] = "console"
        self.assertEqual(profiles.compile_profile(DECK, True, original, external=True), legacy)
        for appearance in ("", "term", "custom", {}, True):
            original["appearance"] = appearance
            with self.subTest(appearance=appearance), self.assertRaises(ValueError):
                profiles.compile_profile(DECK, True, original, external=True)
        for appearance in ("native", "console"):
            source = design_source()
            source["appearance"] = appearance
            with self.subTest(appearance=appearance), self.assertRaises(ValueError):
                profiles.compile_profile(DECK, True, source, external=True)
        source = design_source()
        source["appearance"] = "custom"
        self.assertEqual(profiles.compile_profile(DECK, True, source, external=True),
                         profiles.compile_profile(DECK, True, design_source(), external=True))

    def test_native_display_and_logo(self):
        with tempfile.TemporaryDirectory() as tmp:
            branch = Path(tmp)
            key = Ed25519PrivateKey.generate()
            source = branch / "theme.json"
            factory = profiles.source(DECK, False)
            factory.update(theme="new.original", version="1.0.0")
            source.write_text(json.dumps(factory), encoding="utf-8")
            archive = release.pack_source(source, DECK, key, branch / "copy")
            identity, version, data, raw = release.load(archive, DECK, key.public_key())
            self.assertIn(b"default_variant=native\n", data["theme.ini"])
            self.assertIn(b"theme_api=3.1\n", data["theme.ini"])
            self.assertEqual(release.AUTH.unpack(data[release.RECEIPT][:256])[1], 2)
            record = release.assets.RECORD
            rows = record.iter_unpack(data["assets.index"][16:])
            factory_rows = record.iter_unpack(bundle.files(DECK, False)["assets.index"][16:])
            for row, original in zip(rows, factory_rows, strict=True):
                if row[0] != 18:
                    self.assertEqual(row, original)
                    continue
                tiles = [data[f"assets/18{s}.bin"] for s in ("", "-1", "-2", "-3", "-4", "-5", "-6", "-7")]
                self.assertEqual(row[:5], (18, 243, 160, 486, 116736))
                self.assertEqual(row[-1], hashlib.sha256(b"".join(tiles)).digest())
                # Reassemble the two planes and compare to the original pixels, including alpha.
                split = 12 + 2 * 243 * 20
                pixels = b"".join(f[12:split] for f in tiles) + b"".join(f[split:] for f in tiles)
                self.assertEqual(pixels, release.assets._source("logo")[2])
            self.assertEqual(len(data), len(bundle.CORE) + 1 + 40 + 7)
            self.assertLessEqual(max(map(len, data.values())), 16384)
            sd = branch / "sd"
            sd.mkdir()
            card.operate(sd, DECK, data, raw, "install", identity, version)
            db = card.Card(sd, DECK)
            row, = db.rows
            self.assertEqual((row.root(db) / "assets/18-7.bin").read_bytes(),
                             data["assets/18-7.bin"])
            images = branch / "images"
            images.mkdir()
            logo = release.assets._header(243, 160) + b"\x00\x1f" * (243*160) + b"\xff" * (243*160)
            (images / "18.bin").write_bytes(logo)
            (images / "1.bin").write_bytes(HERO)
            replaced = release.pack_source(source, DECK, key, branch / "new", images)
            _, _, changed, _ = release.load(replaced, DECK, key.public_key())
            self.assertEqual(changed["assets/1.bin"], HERO)
            self.assertNotEqual(changed["assets.index"], data["assets.index"])
            tile = release.assets._header(243, 20) + b"\x00\x1f" * (243*20) + b"\xff" * (243*20)
            for suffix in ("", "-1", "-2", "-3", "-4", "-5", "-6", "-7"):
                self.assertEqual(changed[f"assets/18{suffix}.bin"], tile)
            (images / "18-1.bin").write_bytes(tile)
            with self.assertRaises(ValueError):
                release.pack_source(source, DECK, key, branch / "mixed", images)

    def test_mixed_catalog_minor_versions(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sd = root / "sd"
            sd.mkdir()
            key = Ed25519PrivateKey.generate()
            src = root / "theme.json"
            for i, appearance in enumerate(("console", "custom", "native")):
                source = design_source()
                source.update(theme="sample." + appearance, appearance=appearance)
                if appearance != "custom":
                    source.pop("design")
                src.write_text(json.dumps(source), encoding="utf-8")
                archive = release.pack_source(src, DECK, key, root)
                name, version, data, raw = release.load(archive, DECK, key.public_key())
                minor = int(i > 0)
                self.assertEqual(release.AUTH.unpack(data[release.RECEIPT][:256])[1], 1 + minor)
                self.assertIn(f"theme_api=3.{minor}\n".encode(), data["package.ini"])
                card.operate(sd, DECK, data, raw, "install", name, version)
                card.operate(sd, DECK, data, raw, "activate", name, version)
                db = card.Card(sd, DECK)
                self.assertEqual(db.current, db.rows[i].reference)
            self.assertEqual([bundle.ENTRY.unpack(row.raw[:-4])[7:9] for row in db.rows],
                             [(3, 0), (3, 1), (3, 1)])
            fields = list(bundle.ENTRY.unpack(db.rows[-1].raw[:-4]))
            fields[8] = 2
            with self.assertRaises(ValueError):
                card.Record.parse(bundle.with_crc(bundle.ENTRY.pack(*fields)), DECK)

    def test_strict_source(self):
        for broken in (
            None, [], {"script": "run"}, {"colors": {"extra5": "#FFFFFF"}},
            {"colors": {"extra2": "#FFFFF"}}, {"colors": {"extra1": 5}},
            {"surfaces": {"map": {"fill": "missing"}}},
            {"surfaces": {"panel": {"ink": "panel", "fill": "panel"}}},
            {"surfaces": {"focus": {"radius": -1}}},
            {"surfaces": {"bar": {"width": True}}},
            {"surfaces": {"unknown": {}}}, {"surfaces": {"header": {"callback": "ok"}}},
            {"launcher": {"panel": "top"}}, {"launcher": {"hero": "file:///photo"}},
            {"launcher": {"meter": 1}}, {"launcher": {"icon": 15}},
            {"alternate_launcher": {"percent": 49}}, {"chat": {"width": 54}},
            {"chat": {"shape": ["tail"]}}, {"chat": {"padding_y": 2.0}},
        ):
            source = design_source()
            source["design"] = broken
            with self.subTest(broken=broken), self.assertRaises(ValueError):
                profiles.compile_profile(DECK, True, source, external=True)
        for term in (False, True):
            source = profiles.source(DECK, term)
            source["design"] = {}
            with self.assertRaises(ValueError):
                profiles.compile_profile(DECK, term, source)
        with self.assertRaises(ValueError):
            profiles.compile_profile(DECK, True, profiles.source(DECK, True),
                                     external=True, hero=HERO)

    def test_wire_revalidation(self):
        raw = profiles.compile_profile(DECK, True, design_source(), external=True)
        for offset, value in ((0, 0), (4, 1), (4, 2), (17, 14), (18, 10), (19, 14),
                              (20, 25), (21, 5), (22, 16), (83, 13), (86, 3), (91, 95),
                              (92, 3), (93, 23), (98, 2), (100, 1), (109, 65)):
            broken = bytearray(raw)
            broken[-110+offset] = value
            with self.subTest(offset=offset, value=value), self.assertRaises(ValueError):
                release.validate_layout(DECK, bytes(broken))
        for broken in (raw[:76] + bytes(4) + raw[80:], raw[:-1], raw + b"\0"):
            with self.assertRaises(ValueError):
                release.validate_layout(DECK, broken)
        # A valid CRC and length cannot make a v2 suffix or an invalid v3 legal.
        for version, tail in ((2, raw[-110:]), (3, b""), (3, raw[-109:]), (4, raw[-110:])):
            damaged = bytearray(raw[:-110] + tail)
            damaged[4] = version
            struct.pack_into("<H", damaged, 42, len(damaged))
            damaged[0:80] = bundle.with_crc(damaged[:76])
            with self.assertRaises(ValueError):
                release.validate_layout(DECK, bytes(damaged))

    def test_signed_illustration_and_install(self):
        with tempfile.TemporaryDirectory() as work:
            branch = Path(work)
            key = Ed25519PrivateKey.generate()
            source = branch / "theme.json"
            source.write_text(json.dumps(design_source()), encoding="utf-8")
            image = branch / "images"
            image.mkdir()
            for bad in (b"", HERO[:-1], HERO+b"\x00", bytes(len(HERO))):
                (image / "hero.bin").write_bytes(bad)
                with self.assertRaises(ValueError):
                    release.pack_source(source, DECK, key, branch, image)
            (image / "hero.bin").write_bytes(HERO)
            archive = release.pack_source(source, DECK, key, branch, image)
            identity, version, data, raw = release.load(archive, DECK, key.public_key())
            self.assertNotIn("assets/hero.bin", data)
            layout = data["theme.tmb"]
            self.assertLessEqual(len(layout), 16384)
            self.assertEqual(layout[-len(HERO):], HERO)
            self.assertEqual(layout[-len(HERO)-110:-len(HERO)-105], b"TMD1\x01")
            self.assertEqual(release.AUTH.unpack(data[release.RECEIPT][:256])[-1][64:96],
                             hashlib.sha256(layout).digest())
            sd = branch / "sd"
            sd.mkdir()
            card.operate(sd, DECK, data, raw, "install", identity, version)
            db = card.Card(sd, DECK)
            self.assertEqual((db.rows[0].root(db) / "theme.tmb").read_bytes(), layout)
            with self.assertRaises(ValueError):
                release.load(archive, "tab5_touch", key.public_key())
            with self.assertRaises(ValueError):
                release.validate_layout(DECK, layout[:-len(HERO)] + bytes(len(HERO)))


if __name__ == "__main__":
    unittest.main()
