"""Package the four editable example directories without prebuilt art or credentials."""
import importlib.util
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import theme_author as author
import theme_layout as layout

LIBRARY = ROOT / "themes/community"
PAGER = {"pager_compact_lr1121", "pager_compact_sx1262"}
COLOR = PAGER | {"tdeck_full", "tab5_touch", "p4_tft_touch", "p4_amoled_touch"}


class CommunityThemeTests(unittest.TestCase):
    def test_projects(self):
        for identity in ("bluegum.picnic", "grove.quest", "wasteland.rad09", "dispatch.950"):
            with self.subTest(theme=identity):
                root = LIBRARY / identity
                targets = PAGER if identity == "dispatch.950" else COLOR
                self.assertEqual({p.name for p in (root / "profiles").iterdir()}, targets)
                self.assertEqual({p.name for p in (root / "images").iterdir()},
                                 {f"{i}.png" for i in range(1, 41)})
                versions = set()
                for profile in targets:
                    path = root / "profiles" / profile / "theme.json"
                    data = json.loads(path.read_text(encoding="utf-8"))
                    self.assertEqual((data["theme"], data["profile"]), (identity, profile))
                    versions.add(data["version"])
                    author.theme_profiles.compile_profile(profile, True, data, external=True)
                    number = author.theme_profiles.PROFILES.index(profile) + 1
                    for route in layout.registry(number):
                        choices = layout.interaction_options(number, route, custom=True)
                        if not choices:
                            continue
                        name = route["route"]
                        primary = data["layouts"][name]
                        for page in (primary, data["alternate"].get(name, primary)):
                            self.assertIsInstance(page, dict, (identity, profile, name))
                            self.assertIn(page.get("interaction"), choices, (identity, profile, name))
                self.assertEqual(len(versions), 1)

    @unittest.skipUnless(importlib.util.find_spec("PIL"), "PNG source tests require Pillow")
    def test_source_png(self):
        key = Ed25519PrivateKey.generate()
        for identity in ("bluegum.picnic", "grove.quest", "wasteland.rad09", "dispatch.950"):
            with self.subTest(theme=identity), tempfile.TemporaryDirectory() as tmp:
                source = LIBRARY / identity
                work = Path(tmp)
                author.import_png(source / "images", work / "converted", "custom")
                profile = "pager_compact_lr1121"
                path = source / "profiles" / profile / "theme.json"
                pack = author.bundle.release.pack_source
                direct = pack(path, profile, key, work / "direct", source / "images")
                converted = pack(path, profile, key, work / "compiled", work / "converted")
                self.assertEqual(direct.read_bytes(), converted.read_bytes())
                report = author.check(source, require_all=True)
                self.assertEqual(report["theme"], identity)
                self.assertTrue(all(not r["inherited_slots"] for r in report["profiles"]))
                self.assertTrue(all(r["inherited_art"] is None for r in report["profiles"]))

    @unittest.skipUnless(importlib.util.find_spec("PIL"), "PNG source tests require Pillow")
    def test_mixed_art(self):
        sample = LIBRARY / "bluegum.picnic"
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            shutil.copyfile(sample / "images/1.png", folder / "1.png")
            (folder / "1.bin").write_bytes(b"mixed")
            with self.assertRaisesRegex(ValueError, "Unexpected PNG asset"):
                author.check(sample, images=folder)
