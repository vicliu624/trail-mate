import importlib.util
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("locale_validation", ROOT / "tools/validate_locale_packs.py")
AUDIT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(AUDIT)


class TranslationSourceAudit(unittest.TestCase):
    def test_metadata_names_and_overlay_returns_exclude_includes(self):
        source = '''#include "weave/symbols.hpp"
        // return "Comment";
        constexpr const char* names[] = {"Position report", "Weather report"};
        if (overlay == 'I') return "Bidirectional iGate";
        return name != "Unknown symbol";'''
        self.assertEqual([key for key, _ in AUDIT.metadata_ui_literals(source)],
                         ['Position report', 'Weather report', 'Bidirectional iGate', 'Unknown symbol'])
        self.assertEqual([key for key, _ in AUDIT.metadata_ui_literals(source, True)], ['Bidirectional iGate'])

    def test_dynamic_aprs_ui_assignments_exclude_content_and_comments(self):
        source = '''// state->notice = "Comment";
        state->notice = failed ? "Save failed; retry" : "Saved";
        const char* status = "Radio accepted";
        title = stationName(peer) + " / APRS";
        title = std::string(group.name) + " / APRS";
        title = alternate ? "Symbols / Alternate" : "Symbols / Primary";
        auto example = R"(state->notice = "Sample";)";'''
        self.assertEqual([key for key, _ in AUDIT.aprs_assigned_ui_literals(source)],
                         ['Save failed; retry', 'Saved', 'Radio accepted', 'Symbols / Alternate', 'Symbols / Primary'])

    def test_printf_width_and_precision_arguments_are_not_lost(self):
        self.assertEqual(AUDIT.PRINTF_RE.findall('APRS  %.*s-%u  (%u new)'), ['%.*s', '%u', '%u'])
        self.assertEqual(AUDIT.PRINTF_RE.findall('%*.*f / %llu / %%'), ['%*.*f', '%llu', '%%'])

    def test_scoped_aprs_factories_and_formatter_exclude_content(self):
        source = '''label(parent, "Radio"); button(parent, "Scan again", callback);
        format("Received %s / %s", age, bearer);
        ui::i18n::format("Path: %s", path);
        ::ui::components::bottom_bar::add_button(menu, "Older messages", callback);
        contentLabel(parent, "BI8TCX"); formattedLabel(parent, "Already formatted");
        // button(parent, "Comment", callback);
        auto sample = R"(format("Example", data))";'''
        self.assertEqual([key for key, _ in AUDIT.translated_cpp_literals(
            source, {'label': 1, 'button': 1, 'format': 0, '::ui::components::bottom_bar::add_button': 1})],
            ['Radio', 'Scan again', 'Received %s / %s', 'Path: %s', 'Older messages'])
        self.assertEqual(self.keys(source), ['Path: %s'])

    def test_generated_aprs_catalog_titles_labels_and_options(self):
        source = r'''const SettingsPage pages[] = {
{"identity", "APRS / General", "aprs"},
};
{"identity", "Position source", "position.source", "choice", "", "GPS\nManual", false, nullptr, nullptr},
{"identity", "Callsign", "local_station.callsign", "text", "", "", false, nullptr, nullptr},'''
        self.assertEqual(AUDIT.catalog_translation_literals(source),
                         [('APRS / General', 2), ('Position source', 4),
                          ('GPS', 4), ('Manual', 4), ('Callsign', 5)])

    def keys(self, source):
        return [key for key, _ in AUDIT.translated_cpp_literals(source)]

    def test_comments_strings_and_raw_example_code_are_not_calls(self):
        source = '''// tr("Comment")
        /* ui::i18n::tr("Block") */
        auto example = R"sample(ui::i18n::tr("Raw example"))sample";
        auto text = "tr(\\\"Quoted example\\\")";
        ui::i18n::tr("Actual");'''
        self.assertEqual(self.keys(source), ["Actual"])

    def test_multiline_concatenation_and_nested_label_factory(self):
        source = '''ui::i18n::set_label_text(make_label(parent, 3),
                     u8"Route " /* description */ "details");'''
        self.assertEqual(self.keys(source), ["Route details"])

    def test_escaped_quotes_and_newlines_match_runtime_keys(self):
        self.assertEqual(self.keys(r'ui::i18n::tr("Save \\"route\\"\\nnow");'.replace('\\\\', '\\')),
                         ['Save "route"\nnow'])

    def test_raw_literal_argument_preserves_backslashes(self):
        self.assertEqual(self.keys(r'ui::i18n::tr(R"path(Map\folder)path");'), [r'Map\folder'])

    def test_user_content_and_dynamic_expressions_are_not_translation_keys(self):
        source = '''set_label_text_raw(label, "User data");
        set_content_label_text_raw(label, "Chat text");
        set_label_text(label, user.name());
        set_label_text(label, enabled ? "On" : "Off");
        format("Not the i18n formatter");'''
        self.assertEqual(self.keys(source), [])

    def test_format_placeholders_and_source_line_are_retained(self):
        source = '\n\nui::i18n::format("In %d days", days);'
        self.assertEqual(self.keys(source), ["In %d days"])
        offset = AUDIT.translated_cpp_literals(source)[0][1]
        self.assertEqual(source.count('\n', 0, offset) + 1, 3)

    def test_url_slashes_do_not_start_a_comment_inside_a_literal(self):
        self.assertEqual(self.keys('tr("https://example.com/help");'), ["https://example.com/help"])

    def test_declarative_screen_names_are_translated_dynamic_menu_keys(self):
        source = '''out.add({ScreenId::Calculator, "Calculator", true});
        registry.add({ui::menu::ScreenId::Geocaching, "Geocaching"});
        auto example = R"(out.add({ScreenId::Fake, "Example", true}))";'''
        self.assertEqual(self.keys(source), ["Calculator", "Geocaching"])


if __name__ == "__main__":
    unittest.main()
