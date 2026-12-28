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


def dashboard_source(kind, columns, rows, profile=DECK, *, alternate=False):
    source = profiles.source(profile, True)
    source.update(theme="sample." + kind, version="1.0.0", appearance="custom", design={})
    key = "alternate" if alternate else "layouts"
    source[key]["shell.dashboard"].update(type=kind, columns=columns, rows=rows, gap=6)
    return source


class DesignTests(unittest.TestCase):
    def test_composite_choices(self):
        for n in COLOR_PROFILES:
            profile = profiles.PROFILES[n-1]
            routes = [r["route"] for r in profiles.layout.registry(n)]
            source = design_source(profile)
            for key in ("settings.option_detail", "settings.wifi_scan"):
                for variant, start in (("layouts", 4), ("alternate", 8)):
                    offset = 80 + routes.index(key) * 12 + start
                    page = source[variant][key]
                    for mode, action in enumerate(("inspect", "pages", "numbered"), 1):
                        for width, choice in enumerate(("reference", "tiles", "list"), 2):
                            page.update(interaction=action, choice_layout=choice)
                            raw = profiles.compile_profile(profile, True, source, external=True)
                            self.assertEqual(release.validate_layout(profile, raw), "custom")
                            self.assertEqual(raw[offset:offset+2], bytes((width, mode)))
                    for width, mode in ((0, 1), (2, 0), (5, 2), (255, 3)):
                        invalid = bytearray(raw)
                        invalid[offset:offset+2] = bytes((width, mode))
                        with self.assertRaises(ValueError):
                            release.validate_layout(profile, bytes(invalid))
                    del page["interaction"], page["choice_layout"]

        for key, extra in (("settings.option_detail", {}),
                           ("settings.wifi_scan", {"interaction": "unknown"}),
                           ("themes.preview", {"interaction": "pages"}),
                           ("themes.activate", {"interaction": "inspect"})):
            source = design_source()
            source["layouts"][key].update(choice_layout="tiles", **extra)
            with self.assertRaises(ValueError):
                profiles.compile_profile(DECK, True, source, external=True)
        for invalid in ("grid", "Tiles", None, 2, True, [], {}):
            source = design_source()
            source["alternate"]["settings.wifi_scan"].update(interaction="pages", choice_layout=invalid)
            with self.assertRaises(ValueError):
                profiles.compile_profile(DECK, True, source, external=True)

    def test_interactions_are_independent_of_dashboard_and_other_variant(self):
        for n in COLOR_PROFILES:
            profile = profiles.PROFILES[n-1]
            routes = profiles.layout.registry(n)
            source = design_source(profile)
            original = profiles.compile_profile(profile, True, source, external=True)
            self.assertEqual(original[4], 3)
            for offset, variant in ((5, "layouts"), (9, "alternate")):
                for i, route in enumerate(routes):
                    key = route["route"]
                    for code, choice in enumerate(profiles.layout.INTERACTIONS.get(key, ()), 1):
                        with self.subTest(profile=profile, variant=variant, route=key, mode=choice):
                            page = source[variant][key]
                            page["interaction"] = choice
                            raw = profiles.compile_profile(profile, True, source, external=True)
                            self.assertEqual(release.validate_layout(profile, raw), "custom")
                            expected = bytearray(original)
                            expected[4] = 4
                            expected[:80] = bundle.with_crc(expected[:76])
                            expected[80 + i*12 + offset] = code
                            self.assertEqual(raw, bytes(expected))
                            del page["interaction"]
            source["alternate"] = {}
            source["layouts"]["shell.dashboard"] = "native"
            source["layouts"]["map.workspace"]["interaction"] = "palette"
            raw = profiles.compile_profile(profile, True, source, external=True)
            self.assertEqual(release.validate_layout(profile, raw), "custom")
            self.assertEqual((raw[4], raw[97], raw[101]), (4, 2, 2))

    def test_interactions_reject_mismatched_route_type_or_appearance(self):
        for key, value in (("shell.dashboard", "rail"), ("chat.compose", "thread"),
                           ("themes.activate", "tiles"), ("settings.filters", "inspect"),
                           ("extensions.list", "commands"), ("gps.sky_plot", "rail"),
                           ("chat.inbox", "thread"), ("settings.option_list", "preview"),
                           ("chat.conversation", "ledger"), ("map.workspace", "Rail"),
                           ("map.workspace", None), ("map.workspace", True),
                           ("map.workspace", 1), ("map.workspace", {}), ("map.workspace", [])):
            source = design_source()
            source["alternate"][key]["interaction"] = value
            with self.subTest(key=key, value=value), self.assertRaises(ValueError):
                profiles.compile_profile(DECK, True, source, external=True)
        source = design_source()
        source["layouts"]["map.workspace"]["interaction"] = "floating"
        del source["design"]
        for mode in ("console", "native"):
            with self.assertRaises(ValueError):
                profiles.compile_profile(DECK, True, dict(source, appearance=mode), external=True)
        for n in (2, 5, 6):
            profile = profiles.PROFILES[n - 1]
            source = design_source(profile)
            key = "map.workspace" if n == 2 else "mono.map"
            source["layouts"][key]["interaction"] = "rail"
            with self.assertRaises(ValueError):
                profiles.compile_profile(profile, True, source, external=True)

    def test_interactions_recheck_flow_bytes_and_strict_version(self):
        source = design_source()
        source["alternate"]["map.workspace"]["interaction"] = "rail"
        raw = profiles.compile_profile(DECK, True, source, external=True)
        # ThemeActivate is an Actions layout. Columns, order and mode are
        # independent. ShellStatusBar immediately after it still has no modes.
        activation = 80 + 9 * 12 + 4
        valid = bytearray(raw)
        valid[activation:activation + 4] = bytes((2, 3, 8, 7))
        self.assertEqual(release.validate_layout(DECK, bytes(valid)), "custom")
        for offset, value in ((4, 3), (4, 5), (6, 0), (101, 0), (101, 4), (101, 255),
                              (100, 2), (103, 0), (103, 5), (133, 4), (135, 9), (157, 4),
                              (activation, 3), (activation + 1, 4), (activation + 13, 1)):
            damaged = bytearray(raw)
            damaged[offset] = value
            damaged[:80] = bundle.with_crc(damaged[:76])
            with self.subTest(offset=offset, value=value), self.assertRaises(ValueError):
                release.validate_layout(DECK, bytes(damaged))
        del source["design"]
        del source["alternate"]["map.workspace"]["interaction"]
        for mode in ("native", "console"):
            damaged = bytearray(profiles.compile_profile(DECK, True, dict(source, appearance=mode), external=True))
            damaged[101] = 1
            with self.assertRaises(ValueError):
                release.validate_layout(DECK, bytes(damaged))

    def test_only_interaction_requires_new_receipt_and_catalog_minor(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            key = Ed25519PrivateKey.generate()
            source = design_source()
            source["alternate"]["settings.option_list"]["interaction"] = "inspect"
            path = root / "theme.json"
            path.write_text(json.dumps(source), encoding="utf-8")
            archive = release.pack_source(path, DECK, key, root)
            name, version, data, raw = release.load(archive, DECK, key.public_key())
            self.assertEqual(release.AUTH.unpack(data[release.RECEIPT][:256])[1], 3)
            self.assertIn(b"theme_api=3.2\n", data["package.ini"])
            for command in ("offer", "install", "activate"):
                card.operate(root / "sd", DECK, data, raw, command, name, version)
                db = card.Card(root / "sd", DECK)
                self.assertEqual(bundle.ENTRY.unpack(db.rows[0].raw[:-4])[7:9], (3, 2))
            self.assertEqual(db.current, db.rows[0].reference)

    def test_only_pager_rails_allow_eight_icons(self):
        for number in COLOR_PROFILES:
            profile = profiles.PROFILES[number - 1]
            columns = profiles.layout.GRID_MAX[number - 1][0]
            maximum = 8 if number in (3, 4) else columns
            with self.subTest(profile=profile):
                if number in (3, 4):
                    self.assertEqual(columns, 6)
                source = dashboard_source("rail", maximum, 1, profile)
                source["alternate"] = {}
                source["design"] = {"launcher": {"panel": "top"}, "alternate_launcher": {"panel": "bottom"}}
                raw = profiles.compile_profile(profile, True, source, external=True)
                self.assertEqual(release.validate_layout(profile, raw), "custom")
                self.assertEqual(raw[84:92], bytes([maximum, 1, 6, 16]) * 2)
                for offset in (84, 88):
                    broken = bytearray(raw)
                    broken[offset] = maximum + 1
                    with self.assertRaises(ValueError):
                        release.validate_layout(profile, bytes(broken))
                for mode, width, rows in (("rail", maximum + 1, 1), ("grid", columns + 1, 2),
                                          ("pages", columns + 1, 2)):
                    invalid = dashboard_source(mode, width, rows, profile)
                    with self.assertRaises(ValueError):
                        profiles.compile_profile(profile, True, invalid, external=True)

    def test_rail_bands_preserve_wire_size_and_validate_each_slot(self):
        for n in COLOR_PROFILES:
            profile = profiles.PROFILES[n - 1]
            source = dashboard_source("rail", 3, 1, profile)
            source["alternate"] = {}
            source["design"] = {"launcher": {"panel": "top", "percent": 24},
                                "alternate_launcher": {"panel": "bottom", "percent": 48}}
            with self.subTest(profile=profile):
                raw = profiles.compile_profile(profile, True, source, external=True)
                self.assertEqual(release.validate_layout(profile, raw), "custom")
                self.assertEqual(raw[4], 4)
                self.assertEqual(len(raw), len(profiles.records(profile)[1]) + 110)
                self.assertEqual(raw[-18:-15], bytes([3, 24, 0]))
                self.assertEqual(raw[-9:-6], bytes([4, 48, 0]))
                self.assertEqual(raw[-12], 0)
                self.assertEqual(raw[-3], 0)
                for slot in (-18, -9):
                    for field, value in ((0, 5), (1, 23), (1, 49), (2, 1), (2, 2), (2, 3), (6, 1)):
                        broken = bytearray(raw)
                        broken[slot + field] = value
                        with self.subTest(slot=slot, field=field, value=value), self.assertRaises(ValueError):
                            release.validate_layout(profile, bytes(broken))

    def test_rail_bands_reject_other_layouts_and_inherited_art_or_meter(self):
        for panel in ("top", "bottom"):
            source = dashboard_source("rail", 3, 1, alternate=True)
            source["design"] = {"launcher": {"panel": "left", "art": "icon", "meter": True},
                                "alternate_launcher": {"panel": panel, "art": "none", "meter": False}}
            raw = profiles.compile_profile(DECK, True, source, external=True)
            self.assertEqual(raw[-8], 36)
            for field in ("art", "meter"):
                override = source["design"]["alternate_launcher"]
                value = override.pop(field)
                with self.subTest(panel=panel, inherited=field), self.assertRaisesRegex(ValueError, "alternate_launcher"):
                    profiles.compile_profile(DECK, True, source, external=True)
                override[field] = value
            for kind, width, height in (("grid", 3, 2), ("pages", 3, 2), ("list", 1, 3), ("native", 1, 2)):
                source = dashboard_source(kind, width, height)
                if kind == "native":
                    source["layouts"]["shell.dashboard"] = "native"
                source["design"] = {"launcher": {"panel": panel}}
                with self.subTest(panel=panel, kind=kind), self.assertRaisesRegex(ValueError, "requires rail"):
                    profiles.compile_profile(DECK, True, source, external=True)
                source["design"] = {}
                broken = bytearray(profiles.compile_profile(DECK, True, source, external=True))
                broken[-18] = 3 if panel == "top" else 4
                with self.assertRaisesRegex(ValueError, "requires rail"):
                    release.validate_layout(DECK, bytes(broken))

    def test_input_modes_are_opt_in_and_bounded_per_profile(self):
        for n, profile in enumerate(profiles.PROFILES, 1):
            cols, rows = profiles.layout.GRID_MAX[n - 1]
            for kind, width, height, flag in (("rail", cols, 1, 16), ("list", 1, rows, 24),
                                               ("pages", cols, rows, 32)):
                for alt in (False, True):
                    source = dashboard_source(kind, width, height, profile, alternate=alt)
                    with self.subTest(profile=profile, kind=kind, alternate=alt):
                        if n not in COLOR_PROFILES:
                            with self.assertRaises(ValueError):
                                profiles.compile_profile(profile, True, source, external=True)
                            continue
                        # A grid on the other variant may still use a detail panel.
                        source["design"] = {"launcher": {"panel": "left" if alt else "none"},
                                            "alternate_launcher": {"panel": "none" if alt else "left"}}
                        raw = profiles.compile_profile(profile, True, source, external=True, hero=HERO)
                        self.assertEqual(release.validate_layout(profile, raw), "custom")
                        self.assertEqual(raw[4:7], bytes([4, n, 1]))
                        self.assertEqual(raw[84+4*alt:88+4*alt], bytes([width, height, 6, flag]))
                        suffix = raw[-110-len(HERO):]
                        self.assertEqual(suffix[:5], b"TMD1\x01")
                        self.assertEqual(suffix[110:], HERO)
                        self.assertEqual(raw[44:76], profiles.layout.CONTRACT)
                        self.assertEqual(len(raw), len(profiles.records(profile)[1]) + 110 + len(HERO))
                        self.assertLessEqual(len(raw), 16384)
                        for mode in ("native", "console"):
                            legacy = dict(source, appearance=mode)
                            legacy.pop("design")
                            with self.assertRaises(ValueError):
                                profiles.compile_profile(profile, True, legacy, external=True)

    def test_input_mode_combinations_and_inheritance(self):
        for kind, width, height in (("rail", 2, 2), ("rail", 5, 1), ("rail", 0, 1),
                                    ("list", 2, 3), ("list", 1, 1), ("list", 1, 5),
                                    ("pages", 1, 1), ("pages", 5, 2), ("pages", True, 2),
                                    ("strip", 2, 2)):
            source = dashboard_source(kind, width, height)
            with self.subTest(mode=kind, size=(width, height)), self.assertRaises(ValueError):
                profiles.compile_profile(DECK, True, source, external=True)
        for kind in ("list", "rail", "pages"):
            for alt in (False, True):
                source = dashboard_source(kind, 1, 1 if kind == "rail" else 2, alternate=alt)
                # An alternate inherits the primary launcher settings, including forbidden ones.
                source["design"] = {"launcher": {"panel": "right"}}
                with self.assertRaises(ValueError):
                    profiles.compile_profile(DECK, True, source, external=True)
                source["design"] = {"launcher": {"decoration": "book"}}
                if kind == "pages":
                    self.assertEqual(profiles.compile_profile(DECK, True, source, external=True)[4], 4)
                else:
                    with self.assertRaises(ValueError):
                        profiles.compile_profile(DECK, True, source, external=True)
        source = dashboard_source("rail", 1, 1)
        source["alternate"] = {}
        source["design"] = {"alternate_launcher": {"panel": "left"}}
        with self.assertRaises(ValueError):
            profiles.compile_profile(DECK, True, source, external=True)
        source["design"] = {}
        raw = profiles.compile_profile(DECK, True, source, external=True)
        self.assertEqual(raw[84:88], raw[88:92])
        self.assertEqual(raw[4], 4)

    def test_input_modes_revalidate_signed_directory_and_recipe(self):
        raw = profiles.compile_profile(DECK, True, dashboard_source("rail", 3, 1), external=True)
        for offset, replacement in (
            (4, b"\x03"), (6, b"\0"), (84, bytes([2, 2, 6, 8])), (84, bytes([3, 2, 6, 16])),
            (84, bytes([2, 2, 6, 24])), (84, bytes([2, 1, 6, 32])), (86, b"\x07"),
            (91, b"\x28"), (99, b"\x10"), (-18, b"\x01"), (-13, b"\x02"),
        ):
            damaged = bytearray(raw)
            damaged[offset:offset+len(replacement)] = replacement
            damaged[:80] = bundle.with_crc(damaged[:76])
            with self.subTest(offset=offset, replacement=replacement), self.assertRaises(ValueError):
                release.validate_layout(DECK, bytes(damaged))
        alt = bytearray(profiles.compile_profile(
            DECK, True, dashboard_source("list", 1, 2, alternate=True), external=True))
        alt[-9] = 1
        with self.assertRaises(ValueError):
            release.validate_layout(DECK, bytes(alt))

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
            for i, appearance in enumerate(("console", "custom", "native", "custom")):
                source = dashboard_source("pages", 2, 3, alternate=True) if i == 3 else design_source()
                source.update(theme="sample." + appearance + str(i), appearance=appearance)
                if appearance != "custom":
                    source.pop("design")
                src.write_text(json.dumps(source), encoding="utf-8")
                archive = release.pack_source(src, DECK, key, root)
                name, version, data, raw = release.load(archive, DECK, key.public_key())
                minor = (0, 1, 1, 2)[i]
                self.assertEqual(release.AUTH.unpack(data[release.RECEIPT][:256])[1], 1 + minor)
                self.assertIn(f"theme_api=3.{minor}\n".encode(), data["package.ini"])
                self.assertIn(f"theme_api=3.{minor}\n".encode(), data["theme.ini"])
                self.assertIn(b"capability_contract=3.0\n", data["theme.ini"])
                card.operate(sd, DECK, data, raw, "install", name, version)
                card.operate(sd, DECK, data, raw, "activate", name, version)
                db = card.Card(sd, DECK)
                self.assertEqual(db.current, db.rows[i].reference)
            self.assertEqual([bundle.ENTRY.unpack(row.raw[:-4])[7:9] for row in db.rows],
                             [(3, 0), (3, 1), (3, 1), (3, 2)])
            fields = list(bundle.ENTRY.unpack(db.rows[-1].raw[:-4]))
            fields[8] = 3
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
