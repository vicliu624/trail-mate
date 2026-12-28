#include "platform/ui/pack_repository_runtime.h"
#include "ui/theme/layout.h"
#include "ui/theme/selection.h"
#include <cassert>
#include <cstdio>
#include <cstring>

namespace ui::skin
{
bool saved = false;
bool writable = false;
bool grid = false;
int writes = 0;
int layout_writes = 0;
bool console() { return false; }
bool next_console() { return saved; }
bool alternate() { return false; }
bool next_alternate() { return saved && grid; }
const char* layout_label() { return next_alternate() ? "Use Term List" : "Use Term Grid"; }
ThemePreview sample{};
bool reviewing = false;
int last_direction = 0;
const ThemePreview* preview() { return reviewing ? &sample : nullptr; }
void browse(int direction)
{
    last_direction = direction;
    sample.confirming = false;
}
int catalog_writes = 0;
const char* manage()
{
    if (!sample.confirming)
    {
        sample.confirming = true;
        return sample.offered ? "Install theme?" : "Uninstall theme? Files stay on card.";
    }
    ++catalog_writes;
    sample.confirming = false;
    sample.offered = !sample.offered;
    return sample.offered ? "Available to install" : "Installed";
}
const char* toggle_layout()
{
    ++layout_writes;
    if (!writable) return "Storage unavailable";
    grid = !next_alternate();
    saved = true;
    return grid ? "Term Grid on restart" : "Term List on restart";
}
const char* selection_label()
{
    if (reviewing && sample.confirming) return "Confirm";
    if (reviewing && sample.offered) return "Install";
    return saved ? "Use Default" : "Use Term";
}
const char* toggle()
{
    ++writes;
    if (!writable) return "Storage unavailable";
    saved = !saved;
    grid = false;
    return "Restart to apply";
}
} // namespace ui::skin

namespace ui::runtime::packs
{
bool is_supported() { return false; }
bool load_installed_packages(std::vector<InstalledPackageRecord>&, std::string&) { return false; }
PackageInstallStatus install_status() { return {}; }
bool fetch_catalog(std::vector<PackageRecord>&, std::string&) { std::abort(); }
bool start_install_package(const PackageRecord&, std::string&) { std::abort(); }
bool uninstall_package(const PackageRecord&, std::string&) { std::abort(); }
} // namespace ui::runtime::packs

namespace ui::i18n
{
void reload_language() {}
bool translated = false;
const char* tr(const char* key)
{
    if (!translated) return key;
    if (std::strcmp(key, "Default") == 0) return "标准";
    if (std::strcmp(key, "Previous") == 0) return "上一版";
    if (std::strcmp(key, "Verified") == 0) return "已验证";
    if (std::strcmp(key, "Installed") == 0) return "已安装";
    if (std::strcmp(key, "SD unavailable") == 0) return "SD 卡不可用";
    if (std::strcmp(key, "%s | %ux%u | %u routes") == 0) return "%s | %ux%u | %u 个页面";
    if (std::strcmp(key, "%s\nNext: %s") == 0) return "%s\n下次：%s";
    if (std::strcmp(key, "Active theme: %s") == 0) return "当前主题：%s";
    if (std::strcmp(key, "Next boot: %s  |  Menu: layout") == 0) return "下次启动：%s";
    return key;
}
template <typename... Args>
std::string format(const char* key, Args... args)
{
    char text[160];
    std::snprintf(text, sizeof(text), tr(key), args...);
    return text;
}
} // namespace ui::i18n

namespace ui::mono::screens::screen_240x320::detail
{
#include "action.inc"
enum class PageKind
{
    Extensions
};
struct Adapter
{
    PageKind page_kind() { return PageKind::Extensions; }
} adapter;
struct State
{
    Adapter* adapter;
    const char *title, *subtitle;
    size_t action_count;
    char notice[64];
} s_state{&adapter};
constexpr int kMargin = 8, kActionTop = 232, kMaxLines = 10;
Action actions[6];
bool visible[6];
std::string lines[kMaxLines];
::ui::skin::Route last_layout{};
void apply_subpage_layout(::ui::skin::Route route) { last_layout = route; }
void set_action(size_t i, const char*, Action action) { actions[i] = action; }
void add_action(const char* name, Action action, int, int, int)
{
    assert(s_state.action_count < 6);
    set_action(s_state.action_count++, name, action);
}
void set_action_visible(size_t i, bool show) { visible[i] = show; }
void set_notice(const char* text) { std::snprintf(s_state.notice, sizeof(s_state.notice), "%s", text); }
void set_text(const char*& field, const char* text) { field = text; }
void clear_lines_from(size_t i)
{
    for (; i < kMaxLines; ++i) lines[i].clear();
}
void set_line(size_t i, const char* text) { lines[i] = text; }
template <typename... Args>
void set_linef(size_t i, const char* format, Args... args)
{
    char text[80];
    std::snprintf(text, sizeof(text), format, args...);
    set_line(i, text);
}
void focus_action(size_t i) { assert(i == 0); }
void set_field(size_t, const char*, const char*) {}
void set_multiline(size_t, size_t, const char*) {}
void set_list_position(size_t, size_t) {}
void set_section(size_t, const char*) {}
void set_list_item(size_t, bool, const char*, ...) {}
size_t list_start(size_t, size_t) { return 0; }
} // namespace ui::mono::screens::screen_240x320::detail

#include "mono.inc"

namespace color
{
struct Menu
{
    bool open = true;
    bool is_open() { return open; }
    void close() { open = false; }
};
enum class MainView
{
    List,
    Theme
};
struct State
{
    Menu menu;
    MainView view = MainView::List;
    int *primary_action_btn, *theme_btn, *body_panel, *detail_back_btn, *uninstall_btn;
} s_runtime;
using lv_event_t = int;
int* lv_event_get_target(lv_event_t* target) { return target; }
std::string status, next, apply;
void set_status_text(const char* text) { status = text; }
void set_header_title(const char*) {}
void clear_body() { s_runtime.uninstall_btn = nullptr; }
void sync_focus_group(int* which) { assert(which == s_runtime.detail_back_btn); }
void on_detail_back_clicked(int*) {}
int lv_color_hex(int c) { return c; }
void create_wrapped_label(int*, const char* text, int) { next = text; }
int* create_action_button(int*, const char* label, void (*clicked)(int*), void*, bool)
{
    static int back, action, uninstall;
    if (clicked == on_detail_back_clicked || std::strcmp(label, "Cancel") == 0) return &back;
    if (std::strcmp(label, "Uninstall") == 0) return &uninstall;
    apply = label;
    return &action;
}
} // namespace color

namespace ui::theme::widgets
{
constexpr int kTextPrimary = 0;
}
namespace color
{
#include "color.inc"
}

int main()
{
    using namespace ui::mono::screens::screen_240x320::detail;
    namespace skin = ui::skin;
    add_extensions_actions();
    configure_extensions_actions();
    assert(visible[5] && actions[5] == Action::ExtensionsTheme);
    assert(handle_extensions_action(actions[5]));
    configure_extensions_actions();
    assert(!visible[5] && visible[0] && visible[1] && visible[2] && actions[2] == Action::ExtensionsTheme);
    assert(handle_extensions_action(actions[0]));
    assert(!skin::writes);
    assert(handle_extensions_action(Action::ExtensionsTheme));
    assert(handle_extensions_action(Action::ExtensionsRefresh));
    assert(handle_extensions_action(actions[1]));
    render_extensions();
    assert(!skin::saved && lines[8] == "Storage unavailable");
    skin::writable = true;
    assert(handle_extensions_action(actions[1]));
    render_extensions();
    assert(skin::saved && lines[1] == "Next boot  Term List" && lines[8] == "Restart to apply");
    assert(lines[5] == "Menu: Use Term Grid");
    assert(handle_extensions_action(actions[2]));
    render_extensions();
    assert(skin::next_alternate() && lines[1] == "Next boot  Term Grid" && lines[5] == "Menu: Use Term List");
    assert(handle_extensions_action(actions[2]));
    render_extensions();
    assert(!skin::next_alternate() && lines[1] == "Next boot  Term List" && skin::layout_writes == 2);
    assert(handle_extensions_action(actions[1]));
    assert(!skin::saved && handle_extensions_action(Action::Back));
    configure_extensions_actions();
    assert(visible[5] && skin::writes == 3);

    int open, stale;
    auto& state = color::s_runtime;
    state.theme_btn = &open;
    color::on_theme_open(&stale);
    assert(state.menu.is_open());
    color::on_theme_open(&open);
    assert(!state.menu.is_open() && color::apply == "Use Term");
    color::on_theme_apply(&stale);
    assert(skin::writes == 3);
    skin::writable = false;
    color::on_theme_apply(state.primary_action_btn);
    assert(color::apply == "Use Term" && color::status == "Storage unavailable");
    skin::writable = true;
    color::on_theme_apply(state.primary_action_btn);
    assert(color::apply == "Use Default" && color::status == "Restart to apply");
    assert(color::next == "Next boot: Term List  |  Menu: layout");
    color::on_theme_open(&open);
    assert(skin::layout_writes == 2);
    state.menu.open = true;
    color::on_theme_open(&stale);
    color::on_theme_apply(state.primary_action_btn);
    assert(skin::writes == 5 && skin::layout_writes == 2 && state.menu.is_open());
    skin::writable = false;
    color::on_theme_open(&open);
    assert(!skin::next_alternate() && color::status == "Storage unavailable" && !state.menu.is_open());
    skin::writable = true;
    state.menu.open = true;
    color::on_theme_open(&open);
    assert(skin::next_alternate() && color::next == "Next boot: Term Grid  |  Menu: layout");
    assert(color::apply == "Use Default" && color::status == "Term Grid on restart");
    state.menu.open = true;
    color::on_theme_open(&open);
    assert(!skin::next_alternate() && skin::layout_writes == 5 && color::status == "Term List on restart");
    color::on_theme_apply(state.primary_action_btn);
    assert(!skin::saved && skin::writes == 6);
    skin::reviewing = true;
    skin::sample = skin::ThemePreview{"trailmate.term 1.0.0 List", "Default", "2/2 ridge.night 1.0.0", 1, 4, 61, false, false, true, true};
    assert(handle_extensions_action(Action::ExtensionsTheme));
    configure_extensions_actions();
    render_extensions();
    assert(visible[3] && visible[4] && skin::last_direction == 0);
    assert(lines[4] == "2/2 ridge.night 1.0.0");
#if TRAIL_MATE_PHONE_UI
    assert(last_layout == skin::Route::Preview);
#endif
    assert(handle_extensions_action(actions[3]) && skin::last_direction == 1);
    assert(handle_extensions_action(actions[4]) && skin::last_direction == -1);
    skin::sample.selected = true;
    render_extensions();
#if TRAIL_MATE_PHONE_UI
    assert(last_layout == skin::Route::Restore);
#endif
    color::show_theme(nullptr);
    assert(color::status == "Installed | 1x4 | 61 routes" && color::next == "2/2 ridge.night 1.0.0\nNext: Default");
    ui::i18n::translated = true;
    color::show_theme(nullptr);
    assert(color::status == "已安装 | 1x4 | 61 个页面" && color::next == "2/2 ridge.night 1.0.0\n下次：标准");
    skin::sample.previous = true;
    skin::sample.columns = 3;
    skin::sample.rows = 2;
    skin::sample.routes = 48;
    color::show_theme(nullptr);
    assert(color::status == "上一版 | 3x2 | 48 个页面");
    std::strcpy(skin::sample.release, "SD unavailable");
    color::show_theme("SD unavailable");
    assert(color::status == "SD 卡不可用" && color::next == "SD 卡不可用\n下次：标准");
    skin::sample.previous = skin::sample.selected = false;
    skin::sample.offered = true;
    color::show_theme(nullptr);
    assert(color::apply == "Install" && !state.uninstall_btn);
    color::on_theme_apply(state.primary_action_btn);
    assert(color::apply == "Confirm" && skin::catalog_writes == 0);
    color::on_theme_cancel(state.detail_back_btn);
    assert(color::apply == "Install" && !skin::sample.confirming);
    color::on_theme_apply(state.primary_action_btn);
    color::on_theme_apply(state.primary_action_btn);
    assert(skin::catalog_writes == 1 && !skin::sample.offered && state.uninstall_btn);
    color::on_theme_remove(&stale);
    assert(!skin::sample.confirming);
    color::on_theme_remove(state.uninstall_btn);
    assert(skin::sample.confirming && !state.uninstall_btn);
    color::on_theme_apply(state.primary_action_btn);
    assert(skin::catalog_writes == 2 && skin::sample.offered && !state.uninstall_btn);
    configure_extensions_actions();
    assert(!visible[2] && !visible[5]);
    assert(handle_extensions_action(actions[1]));
    configure_extensions_actions();
    assert(!visible[3] && !visible[4] && !visible[5] && skin::sample.confirming);
    assert(handle_extensions_action(actions[0]) && !skin::sample.confirming);
    assert(handle_extensions_action(actions[1]) && handle_extensions_action(actions[1]));
    configure_extensions_actions();
    assert(visible[5] && visible[2] && skin::catalog_writes == 3);
    skin::sample.locked = true;
    configure_extensions_actions();
    assert(!visible[5] && handle_extensions_action(Action::ExtensionsRemove) && !skin::sample.confirming);
    skin::sample.locked = false;
    assert(handle_extensions_action(actions[5]) && handle_extensions_action(actions[1]));
    assert(skin::catalog_writes == 4 && skin::sample.offered);
    skin::reviewing = false;
    color::show_theme(nullptr);
    assert(color::next == "下次启动：标准");
    assert(skin::writes == 6 && skin::layout_writes == 5);
}
