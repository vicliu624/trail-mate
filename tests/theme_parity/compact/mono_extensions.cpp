// Keep the active theme and storage untouched. Only the three strings and the
// reviewed catalog entry are held equal in the metadata-controlled captures.
#include "extensions_page.cpp"
#include "parity.h"
#include <cassert>

using ui::skin::ThemePreview;
namespace
{
ThemePreview controlled{};
bool comparing = false;
} // namespace

extern "C" const ThemePreview* __real__ZN2ui4skin7previewEv();
extern "C" const ThemePreview* __wrap__ZN2ui4skin7previewEv()
{
    return comparing ? &controlled : __real__ZN2ui4skin7previewEv();
}
extern "C" const char* __real__ZN2ui4skin15selection_labelEv();
extern "C" const char* __wrap__ZN2ui4skin15selection_labelEv()
{
    if (comparing) return controlled.selected ? "Use Default" : "Use theme";
    return __real__ZN2ui4skin15selection_labelEv();
}
extern "C" const char* __real__ZN2ui4skin12layout_labelEv();
extern "C" const char* __wrap__ZN2ui4skin12layout_labelEv()
{
    return comparing ? "Native" : __real__ZN2ui4skin12layout_labelEv();
}

void extension_cases()
{
    using namespace ui::mono::screens::screen_240x320::detail;
    using View = ExtensionsPageState::Route;
    auto& page = s_extensions_page_state;
    auto visit = [&page](Action action, View expected, const char* route, const char* name)
    {
        assert(handle_extensions_action(action));
        refresh_page();
        assert(page.route == expected);
        parity::frame(route, name);
    };
    visit(Action::ExtensionsDetails, View::Groups, "MonoExtensions", "language-groups");
    assert(handle_extensions_action(Action::ExtensionsNext));
    visit(Action::ExtensionsDetails, View::List, "MonoExtensions", "catalog");
    assert(!page.installed && selected_extension() && !selected_extension()->installed);
    visit(Action::ExtensionsDetails, View::Detail, "MonoExtensions", "package");
    visit(Action::ExtensionsApply, View::ConfirmInstall, "ConfirmInstall", "install");
    assert(handle_extensions_action(Action::ExtensionsCancel));
    assert(handle_extensions_action(Action::Back));
    assert(handle_extensions_action(Action::Back));
    assert(page.route == View::Groups && !page.installed);
    // The simulator has no durable package storage. Mark one of its fixture
    // records installed to exercise the real Installed -> Remove path.
    page.packages.back().installed = true;
    assert(handle_extensions_action(Action::ExtensionsPrevious));
    visit(Action::ExtensionsDetails, View::List, "MonoExtensions", "installed-packs");
    assert(selected_extension() && selected_extension()->installed);
    assert(handle_extensions_action(Action::ExtensionsDetails));
    visit(Action::ExtensionsRemove, View::ConfirmRemove, "ConfirmRemove", "remove");
    assert(handle_extensions_action(Action::ExtensionsCancel));
    assert(handle_extensions_action(Action::Back));
    assert(handle_extensions_action(Action::Back));
    assert(handle_extensions_action(Action::Back));
    assert(page.route == View::Sections && !page.theme);
    assert(handle_extensions_action(Action::ExtensionsNext));
    visit(Action::ExtensionsDetails, View::Groups, "MonoExtensions", "theme-groups");
    visit(Action::ExtensionsDetails, View::Theme, "MonoExtensions", "actual-identity");
    comparing = true;
    controlled = ThemePreview{"Default", "Default", "author.mirror 1.0.0"};
    controlled.valid = true;
#ifdef TRAIL_MATE_TDECK_PRO_A7682E
    controlled.routes = 45;
#else
    controlled.routes = 40;
#endif
    refresh_page();
    parity::frame("Preview", "installed");
    controlled.selected = true;
    controlled.locked = true;
    std::snprintf(controlled.active, sizeof(controlled.active), "author.mirror");
    std::snprintf(controlled.next, sizeof(controlled.next), "author.mirror");
    refresh_page();
    parity::frame("Restore", "active");
    comparing = false;
}
