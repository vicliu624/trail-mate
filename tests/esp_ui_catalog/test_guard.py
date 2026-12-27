"""Mutation checks for ESP entry and component ownership rules, without editing the tree."""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import runpy
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
GUARD = ROOT / "tools/architecture/check_esp_ui_entries.py"
SHARED = ROOT / "modules/ui_shared/src/ui"


class GuardTest(unittest.TestCase):
    def test_production(self):
        with redirect_stdout(StringIO()):
            runpy.run_path(str(GUARD))

    def test_mutations(self):
        cases = [
            (SHARED / "app_catalog_builder.cpp", "add(&s_contacts_app);", "", "Catalogue ID drift"),
            (ROOT / "modules/ui_presentation/src/page/page_manifest.cpp",
             'PageId::Gps, "gps"', 'PageId::Gps, "wrong"', "Presentation key drift"),
            (SHARED / "widgets/reticulum_call_overlay.cpp", "ui_present_interruption_app(",
             "ui_open_app(", "Review entry owner"),
            (SHARED / "screens/team/team_page_components.cpp", "#include",
             "lv_obj_get_child(panel, -1);\n#include", "positional child lookup"),
            (SHARED / "screens/team/team_page_components.cpp", "#include",
             "app::configFacade();\n#include", "component service boundary"),
        ]
        read = Path.read_text
        for target, old, new, expected in cases:
            with self.subTest(path=target, expected=expected):
                def substitute(path, *args, **kwargs):
                    body = read(path, *args, **kwargs)
                    return body.replace(old, new) if path == target else body

                with patch.object(Path, "read_text", substitute), self.assertRaisesRegex(SystemExit, expected):
                    runpy.run_path(str(GUARD))


if __name__ == "__main__":
    unittest.main()
