"""Catch chat notice keys selected before the LVGL translation call."""

import importlib.util
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("locale_validation", ROOT / "tools/validate_locale_packs.py")
AUDIT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(AUDIT)


class CommunicationLocales(unittest.TestCase):
    def test_runtime_notice_and_action_keys(self):
        shared = ROOT / "modules/ui_shared"
        chat = shared / "src/ui/screens/chat"
        providers = shared / "include/ui/presentation_sources"
        # These files choose static feedback text, while the notification
        # presenter translates the chosen key later. User message content
        # and radio names are data and must not be used as dictionary keys.
        keys = set()
        for path in (providers / "draft_submission.h", providers / "mesh_conversations.h",
                     chat / "chat_team_workflow.cpp", chat / "chat_page_runtime.cpp",
                     chat / "chat_ui_controller.cpp"):
            source = path.read_text(encoding="utf-8")
            keys.update(key for key, _ in AUDIT.metadata_ui_literals(source, returns_only=True)
                        if re.search("[A-Za-z]", key))
            keys.update(key for key, _ in AUDIT.translated_cpp_literals(
                source, {"::ui::feedback::show_notice": 0, "visit": 0}) if re.search("[A-Za-z]", key))

        # These states and menu labels include conditional expressions,
        # which are intentionally excluded from direct literal extraction.
        keys.update((
            "Received", "Volatile: lost on restart", "Waiting APRS ACK",
            "APRS ACK received", "Radio accepted", "Outcome unknown",
            "Incoming message cancelled", "Unable to cancel incoming message",
            "Previous page", "Next page", "Switch symbol table", "Show all symbols",
            "Assigned symbols only", "Remove from Contacts", "Add to Contacts",
        ))
        self.assertTrue({"Chat destination unavailable", "Message unavailable",
                         "Radio not ready", "Team chat unsupported"}.issubset(keys))
        tables = AUDIT.discover_locale_files(ROOT / "packs")
        self.assertGreaterEqual(len(tables), 13)
        for path in tables:
            with self.subTest(locale=path.parent.name):
                rows, _, errors = AUDIT.parse_tsv(path)
                self.assertEqual(errors, [])
                self.assertEqual(keys.difference(rows), set())
                for key in keys:
                    self.assertTrue(rows[key].strip(), key)
                    self.assertEqual(AUDIT.placeholders(key), AUDIT.placeholders(rows[key]), key)
