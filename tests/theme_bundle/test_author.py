"""Run the AI-facing author workflow with no access to a release key."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import theme_author as author
import theme_profiles as profiles


class AuthorWorkflow(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / "project"

    def test_complete_profiles_and_fail_before_creating(self):
        with self.assertRaises(ValueError):
            author.initialize(self.path, profiles.PROFILES, "custom", "ridge.test", "1.0.0")
        self.assertFalse(self.path.exists())
        for name in profiles.PROFILES:
            for appearance in ("native", "console"):
                source = author.template(name, appearance, "ridge.test", "1.0.0")
                self.assertEqual(source["layouts"], profiles.source(name, appearance == "console")["layouts"])
        supported = [profiles.PROFILES[n-1] for n in author.theme_design.PROFILE_IDS]
        for appearance in ("native", "console"):
            with self.assertRaises(ValueError):
                author.template("tdeck_full", appearance, "ridge.test", "1.0.0", menu="rail")
        for name in supported:
            for menu in (None, "grid", "rail", "list", "pages"):
                data = author.template(name, "custom", "ridge.test", "1.0.0", menu)
                wire = profiles.compile_profile(name, True, data, external=True)
                self.assertEqual(wire[4], 3 if menu in (None, "grid") else 4)
                design = data["design"]
                self.assertEqual(design["launcher"]["panel"], "none")
                for variant in ("layouts", "alternate"):
                    self.assertEqual(data[variant]["shell.dashboard"]["type"], menu or "grid")
                for key in ("card", "focus", "pressed"):
                    self.assertEqual(design["surfaces"][key]["width"], 0)
        author.initialize(self.path, supported, "custom", "ridge.test", "1.0.0")
        with self.assertRaises(FileExistsError):
            author.initialize(self.path, supported, "custom", "ridge.test", "1.0.1")
        result = author.check(self.path)
        self.assertEqual(len(result["profiles"]), 6)
        for row in result["profiles"]:
            self.assertEqual(row["inherited_slots"], list(range(1, 41)))
            self.assertGreater(row["routes"], 0)
        with self.assertRaisesRegex(ValueError, "Missing image slots"):
            author.check(self.path, require_all=True)
        self.assertFalse(list(self.path.rglob("*.pem")))
        self.assertFalse(list(self.path.rglob("*.tmt")))

    def test_reject_omissions(self):
        author.initialize(self.path, ["tdeck_full"], "native", "ridge.test", "1.0.0")
        self.assertEqual(author.check(self.path)["profiles"][0]["inherited_art"], "factory")
        file = self.path / "profiles/tdeck_full/theme.json"
        data = json.loads(file.read_text(encoding="utf-8"))
        del data["layouts"]["map.workspace"]
        file.write_text(json.dumps(data), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "map.workspace"):
            author.check(self.path)

    def test_png_conversion(self):
        try:
            from PIL import Image
        except ImportError:
            self.skipTest("Install Pillow to exercise the PNG importer")
        src = self.path / "art"
        src.mkdir(parents=True)
        Image.new("RGBA", (64, 64), (255, 0, 0, 99)).save(src / "hero.png")
        output = self.path / "converted"
        with self.assertRaises(ValueError):
            author.import_png(src, output, "native")
        author.import_png(src, output, "custom")
        raw = (output / "hero.bin").read_bytes()
        self.assertEqual(raw, author.theme_assets._header(64, 64) + b"\x00\xf8" * 4096 + bytes([99]) * 4096)
        Image.new("RGBA", (64, 64)).save(src / "18.png")
        with self.assertRaisesRegex(ValueError, "90x59"):
            author.import_png(src, self.path / "other", "custom")
        self.assertFalse((self.path / "other").exists())


if __name__ == "__main__":
    unittest.main()
