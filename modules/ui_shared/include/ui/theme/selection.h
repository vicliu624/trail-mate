#pragma once

namespace ui::skin
{
#if defined(TRAIL_MATE_THEME_RUNTIME)
void initialize(bool menu);
bool rescue();
bool next_console();
bool alternate();
bool next_alternate();
enum class ThemeScope : unsigned char
{
    All,
    Installed,
    Uninstalled,
    Current
};
// Filled only while reviewing a signed SD library. Browsing never commits a choice.
struct ThemePreview
{
    char active[30]{};
    char next[30]{};
    char release[40]{};
    unsigned char columns = 0, rows = 0, routes = 0;
    bool previous = false;
    bool selected = false;
    bool valid = false;
    bool multiple = false;
    bool verification_failed = false;
    bool offered = false;
    bool locked = false;
    bool confirming = false;
    ThemeScope scope = ThemeScope::All;
    bool removable() const { return valid && !offered && !locked && !selected && !previous; }
    bool can_change_layout() const { return valid && !offered && !confirming; }
};
// First call starts confirmation. Only a second call for the same reviewed
// release may change the catalog. Browsing cancels the confirmation.
const char* manage();
// 0 opens a group, +/-1 pages within it, 2 rechecks the reviewed release.
// Current keeps the group across cancellation and media changes.
void browse(int direction, ThemeScope scope = ThemeScope::Current);
bool preview_stale();
const ThemePreview* preview();
const char* layout_label();
const char* toggle_layout();
const char* selection_label();
const char* toggle();
#endif
#if defined(TRAIL_MATE_THEME_TEST) || defined(TRAIL_MATE_THEME_RUNTIME)
bool console();
#else
inline constexpr bool console()
{
    return false;
}
#endif
} // namespace ui::skin
