"""Round-trip all nine SDK profiles through the shipped authoring and reader rules."""

import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from scripts import theme_sdk as sdk


class SdkTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.root = Path(tmp.name)
        cls.out = cls.root / "3.0"
        sdk.export_sdk(cls.out)
        cls.tables = {path.stem: json.loads(path.read_bytes()) for path in cls.out.glob("*.json")}

    def test_exports(self):
        sdk.verify_sdk(self.out)
        expected = {"actions", "assets", "capabilities", "routes", "slots", "targets", "tokens"}
        self.assertEqual(self.tables.keys(), expected)
        manifest = (self.out / sdk.CHECKSUMS).read_text(encoding="ascii").splitlines()
        self.assertEqual([row[66:] for row in manifest], sorted(
            [key + ".json" for key in expected] + [sdk.FIXTURES]))
        for row in manifest:
            digest, name = row.split("  ")
            self.assertEqual(hashlib.sha256((self.out / name).read_bytes()).hexdigest(), digest)
        self.assertEqual(self.tables["routes"], sdk.layout.ROUTES)
        self.assertEqual(self.tables["tokens"]["order"], sdk.profiles.TOKENS)
        self.assertEqual(self.tables["capabilities"]["capability_contract"], "3.0")
        self.assertEqual(self.tables["capabilities"]["device_validation"], "pending")
        for route, slots in zip(sdk.layout.ROUTES, self.tables["slots"], strict=True):
            self.assertEqual(slots["required"], sdk.layout.slots(route))
            self.assertEqual(slots["route_id"], route["id"])
        actions = self.tables["actions"]
        self.assertFalse(actions["theme_can_dispatch"])
        self.assertEqual({p["route_id"]: p["actions"] for p in actions["reorderable_pairs"]},
                         {r["id"]: r["actions"] for r in sdk.layout.ROUTES if "actions" in r})
        # The watch has no voice action pair. Keeping the two Cancel IDs distinct
        # catches accidental assignment by display position or sorted slot name.
        self.assertEqual([e["values"]["Cancel"] for e in actions["firmware_enums"]
                          if e["enum"] == "ActionIntent"], [4, 2])
        images = self.tables["assets"]["assets"]
        self.assertEqual([row["name"] for row in images], list(sdk.assets.ASSET_NAMES))
        self.assertTrue(all(row["sd"]["image_bytes"] <= 16384 for row in images))
        logo = images[sdk.assets.LOGO_ID - 1]
        self.assertEqual((logo["sd"]["width"], logo["sd"]["height"]), (90, 59))
        self.assertNotEqual(logo["factory"], logo["sd"])

    def test_dashboard_extension_is_profile_and_version_specific(self):
        caps = self.tables["capabilities"]
        self.assertEqual(caps["supported_theme_apis"], ["3.0", "3.1", "3.2"])
        self.assertEqual(caps["theme_api"], "3.0")
        self.assertEqual(caps["appearance"]["custom"]["theme_api"], "3.1")
        self.assertEqual(caps["design"]["magic"], "TMD1")
        self.assertEqual(caps["design"]["fixed_bytes"], 110)
        descriptor = caps["layout"]["dashboard"]
        self.assertEqual(descriptor["route"], "shell.dashboard")
        self.assertEqual(descriptor["flags"], {"grid": 8, "rail": 16, "list": 24, "pages": 32})
        self.assertEqual(descriptor["firmware_input_modes"], ["rail", "list", "pages"])
        extension = descriptor["extension"]
        self.assertEqual(extension["appearance"], "custom")
        self.assertEqual(extension["supported_profile_ids"], [1, 3, 4, 7, 8, 9])
        self.assertEqual(caps["design"]["launcher"]["panel"]["enum"], ["none", "left", "right", "top", "bottom"])
        self.assertEqual(extension["panel"], {"rail": ["none", "top", "bottom"],
                                              "list": ["none"], "pages": ["none"]})
        self.assertEqual(extension["rail_band"], {
            "panels": ["top", "bottom"], "art": "none", "meter": False,
            "focused_title_relative_to_icons": {"top": "above", "bottom": "below"},
            "percent": {"min": 24, "max": 48, "default": 36}, "percent_target": "upper_clock_area_height",
            "clock_area": ["date", "time"], "status_position": "top",
        })
        self.assertEqual(extension["forbid_book"], ["rail", "list"])
        self.assertEqual((extension["theme_api"], extension["tmtb_version"],
                          extension["receipt_version"], extension["index_minor"]), ("3.2", 4, 3, 2))
        for target in self.tables["targets"]:
            limits = extension["limits_by_profile"].get(target["profile"])
            if target["id"] not in extension["supported_profile_ids"]:
                self.assertIsNone(limits)
                continue
            rows = [2, target["grid"]["max_rows"]]
            cols = [1, target["grid"]["max_columns"]]
            rail_cols = [1, 8] if target["id"] in (3, 4) else cols
            self.assertEqual(limits, {"rail": {"columns": rail_cols, "rows": [1, 1]},
                                      "list": {"columns": [1, 1], "rows": rows},
                                      "pages": {"columns": cols, "rows": rows}})

    def test_interaction_guide_matches_export(self):
        expected = self.tables["capabilities"]["layout"]["interaction"]["routes"]
        guide, = (ROOT / "docs/locales/zh-Hans/ui-theme-extension").glob("21-*.md")
        for doc in (ROOT / "themes/DESIGN.md", guide):
            with self.subTest(guide=doc.name):
                rows = {}
                for line in doc.read_text(encoding="utf-8").splitlines():
                    cells = re.findall(r"\|\s*`([\w.]+)`", line)
                    if len(cells) != 4 or cells[0] not in expected:
                        continue
                    self.assertNotIn(cells[0], rows)
                    rows[cells[0]] = cells[1:]
                self.assertEqual(rows, expected)

    def test_interaction_routes_are_opt_in_and_ordered(self):
        spec = self.tables["capabilities"]["layout"]["interaction"]
        self.assertEqual(spec["routes"], {
            "gps.sky_plot": ["inspect", "scope", "signals"],
            "map.workspace": ["floating", "palette", "rail"],
            "chat.inbox": ["preview", "tiles", "ledger"],
            "chat.conversation": ["thread", "cards", "log"],
            "settings.option_list": ["inspect", "tiles", "ledger"],
            "settings.filters": ["switcher", "tabs", "commands"],
            "contacts.list": ["preview", "tiles", "ledger"],
            "contacts.detail": ["inspect", "pages", "commands"],
            "team.status": ["preview", "tiles", "ledger"],
            "team.members": ["preview", "tiles", "ledger"],
            "team.member_detail": ["inspect", "pages", "commands"],
            "network.status": ["preview", "tiles", "ledger"],
            "network.detail": ["reading", "pages", "commands"],
            "extensions.list": ["preview", "tiles", "ledger"],
            "extensions.detail": ["inspect", "pages", "commands"],
            "chat.compose": ["focus", "review", "commands"],
            "team.compose": ["focus", "review", "commands"],
            "input.ime": ["inline", "palette", "shortcuts"],
            "input.candidates": ["ribbon", "matrix", "numbered"],
            "map.route_detail": ["inline", "atlas", "layers"],
            "gps.status": ["inspect", "instruments", "console"],
            "tracker.status": ["inspect", "shelf", "commands"],
            "calculator.main": ["preview", "banks", "recall"],
            "agenda.list": ["day", "week", "timeline"],
            "node_info.summary": ["inspect", "pages", "numbered"],
            "music.player": ["transport", "shelf", "jump"],
            "geocaching.list": ["inspect", "pages", "commands"],
            "themes.activate": ["inspect", "pages", "numbered"],
            "protocol_probe.overview": ["inspect", "pages", "numbered"],
            "protocol_probe.detail": ["inspect", "pages", "numbered"],
            "settings.option_detail": ["inspect", "pages", "numbered"],
            "settings.wifi_scan": ["inspect", "pages", "numbered"],
            "themes.preview": ["inspect", "pages", "numbered"],
            "themes.revert_builtin": ["inspect", "pages", "numbered"],
            "input.secret": ["inline", "review", "commands"],
            "settings.editor": ["inline", "review", "commands"],
            "settings.wifi_connect": ["inline", "review", "commands"],
            "usb_storage.status": ["inspect", "pages", "numbered"],
            "walkie.status": ["inspect", "pages", "numbered"],
            "sstv.status": ["inspect", "pages", "numbered"],
        })
        self.assertFalse(spec["required"])
        views = self.tables["capabilities"]["layout"]["choice_layout"]
        self.assertEqual(views["field"], "choice_layout")
        self.assertEqual(views["requires"], "interaction")
        self.assertFalse(views["required"])
        self.assertEqual(views["routes"], {route: ["reference", "tiles", "list"]
                                           for route in ("settings.option_detail", "settings.wifi_scan")})
        self.assertEqual(spec["field"], "interaction")
        self.assertEqual(spec["kinds"], ["Row", "Column", "Editor", "Actions"])
        self.assertEqual(spec["variants"], ["layouts", "alternate"])
        self.assertEqual(spec["appearance"], "custom")
        self.assertEqual(spec["supported_profile_ids"], [1, 3, 4, 7, 8, 9])
        self.assertEqual((spec["theme_api"], spec["tmtb_version"],
                          spec["receipt_version"], spec["index_minor"]), ("3.2", 4, 3, 2))

    def test_wire(self):
        caps = self.tables["capabilities"]
        self.assertEqual(caps["formats"], {"TMTB": 2, "TMIX": 2, "TMTS": 2, "TMRA": 1,
                                           "TMAI": 1, "TMAP": 1})
        self.assertEqual(len(self.tables["targets"]), 9)
        self.assertEqual(caps["layout_sha256"], sdk.layout.CONTRACT.hex())
        self.assertEqual(len(caps["page_kind"]["routes"]), 13)
        fixtures = (self.out / sdk.FIXTURES).read_bytes()
        offset = 0
        for i, item in enumerate(self.tables["targets"], 1):
            profile = sdk.profiles.PROFILES[i - 1]
            self.assertEqual(item["profile"], profile)
            self.assertEqual(item["sd_hardware"], profile != "twatch_compact")
            self.assertEqual(item["index_directory"], f"trailmate/packs/index/{profile}/")
            self.assertEqual(item["id"], i)
            self.assertEqual(item["contract_sha256"], sdk.bundle.contract(profile).hex())
            self.assertEqual(item["required_routes"], [r["id"] for r in sdk.layout.registry(i)])
            options = item["interaction_routes"]
            self.assertEqual(len(options), {1: 40, 3: 40, 4: 40, 7: 37, 8: 40, 9: 40}.get(i, 0))
            enabled = {r["route"] for r in sdk.layout.registry(i)}
            modes = caps["layout"]["interaction"]
            expected = {name: values for name, values in modes["routes"].items()
                        if i in modes["supported_profile_ids"] and name in enabled}
            self.assertEqual(options, expected)
            if profile == "tab5_touch":
                self.assertTrue(options.keys().isdisjoint({"music.player", "geocaching.list", "calculator.main"}))
                self.assertIn("node_info.summary", options)
            capacity = 8 if i < 7 else 16
            self.assertEqual(item["installed_theme_record_capacity"], capacity)
            self.assertEqual(item["index_bytes"], 32 + 256 * capacity)
            self.assertEqual(sdk.card.parse_index(sdk.card.snapshot(capacity, [], 1), capacity, profile),
                             (1, []))
            for identity, raw in zip((sdk.bundle.DEFAULT, sdk.bundle.TERM),
                                     sdk.profiles.records(profile), strict=True):
                block = item["fixtures"][identity]
                self.assertEqual((block["offset"], block["length"]), (offset, len(raw)))
                self.assertEqual(fixtures[offset:offset + len(raw)], raw)
                self.assertEqual(block["sha256"], hashlib.sha256(raw).hexdigest())
                offset += len(raw)
        self.assertEqual(offset, len(fixtures))

    def test_modified(self):
        output = shutil.copytree(self.out, self.root / "changed")
        # A self-consistent replacement of both a file and its checksum must fail.
        for name in ("actions.json", "slots.json", sdk.FIXTURES):
            path = output / name
            original = path.read_bytes()
            altered = original[:-1] + bytes([original[-1] ^ 1])
            path.write_bytes(altered)
            checksums = output / sdk.CHECKSUMS
            manifest = checksums.read_bytes()
            checksums.write_bytes(manifest.replace(hashlib.sha256(original).hexdigest().encode(),
                                                   hashlib.sha256(altered).hexdigest().encode()))
            with self.assertRaisesRegex(ValueError, name):
                sdk.verify_sdk(output)
            path.write_bytes(original)
            checksums.write_bytes(manifest)
        extra = output / "unregistered.json"
        extra.write_bytes(b"{}")
        with self.assertRaises(ValueError):
            sdk.verify_sdk(output)
        with self.assertRaises(ValueError):
            sdk.export_sdk(output)
        self.assertEqual(extra.read_bytes(), b"{}")
        extra.unlink()
        (output / "targets.json").unlink()
        with self.assertRaises(ValueError):
            sdk.verify_sdk(output)

    def test_metadata(self):
        caps = self.tables["capabilities"]
        release = caps["offline_release"]
        self.assertEqual(release["archive_bytes"], 512 * 1024)
        self.assertEqual(release["extracted_bytes"], 768 * 1024)
        self.assertEqual(release["file_count_limit"], 96)
        self.assertEqual(release["required_archive_files"], 47)
        self.assertEqual(release["sd_image_bytes"], 16384)
        for item in self.tables["targets"]:
            i, profile = item["id"], item["profile"]
            state = sdk.bundle.with_crc(sdk.card.STATE.pack(
                b"TMTS", 2, i, 0, 0, 1, bytes(32), bytes(32), 0, 0, 0, 0))
            self.assertEqual(len(state), release["state_bytes"])
            self.assertEqual(sdk.card.parse_state(state, i)[0], 1)
            receipt = sdk.release.receipt(profile, sdk.bundle.TERM, sdk.layout.VERSION,
                                          sdk.bundle.files(profile, True))
            self.assertEqual(len(receipt) + 64, release["receipt_bytes"])
            proof = sdk.release.AUTH.unpack(receipt)
            self.assertEqual(proof[:3], (b"TMRA", 1, i))
            self.assertEqual(proof[5].hex(), item["contract_sha256"])

    @unittest.skipUnless(shutil.which("c++"), "A C++17 compiler is needed for the firmware ABI test")
    def test_reader(self):
        exe = self.root / "read-fixtures"
        subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                        "-I", ROOT / "modules/ui_shared/include",
                        Path(__file__).with_name("read_fixtures.cpp"), "-o", exe], check=True)
        raw = self.out / sdk.FIXTURES
        subprocess.run([exe, raw], check=True)
        bad = self.root / "invalid-fixtures"
        data = bytearray(raw.read_bytes())
        data[sdk.layout.HEADER_SIZE + 1] ^= 1
        bad.write_bytes(data)
        self.assertEqual(subprocess.run([exe, bad]).returncode, 1)


if __name__ == "__main__":
    unittest.main()
