"""Exercise the production package action callbacks against a recording service."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / "modules/ui_shared/src/ui/screens/extensions/extensions_page_runtime.cpp").read_text(encoding="utf8")
program = r"""
#include <cassert>
#include <string>
#include <vector>
#include <utility>
struct lv_obj_t { bool disabled = false; };
using lv_event_t = lv_obj_t;
lv_obj_t* lv_event_get_target(lv_event_t* e) { return e; }
constexpr int LV_STATE_DISABLED = 1;
void lv_obj_clear_state(lv_obj_t* obj, int) { obj->disabled = false; }
void lv_obj_add_state(lv_obj_t* obj, int) { obj->disabled = true; }
namespace packs {
struct PackageRecord {
    std::string id;
    bool compatible_firmware=true, compatible_memory_profile=true, installed=false, update_available=false;
};
int installs, removals;
bool accept;
bool start_install_package(const PackageRecord& p, std::string&) {
    assert(p.id == "chosen"); ++installs; return accept;
}
bool uninstall_package(const PackageRecord& p, std::string&) {
    assert(p.id == "chosen"); ++removals; return accept;
}
}
namespace ui::i18n {
void reload_language(){}
const char* tr(const char* s) { return s; }
}
namespace ui::feedback { void show_notice(const char*, int){} }
void set_status_text(const std::string&){}
void sync_install_ui(bool){}
void refresh_catalog_and_render(){}
void ui_request_rebuild_active_app(){}
constexpr size_t kInvalidIndex = size_t(-1);
enum class MainView { Detail };
struct State {
    lv_obj_t *primary_action_btn, *uninstall_btn;
    bool install_was_busy, install_timer;
    std::string selected_package_id;
    std::vector<packs::PackageRecord> packages;
    MainView view;
} s_runtime;
"""
for start, end in [
    ("bool can_install_or_update(", "const char* primary_action_label("),
    ("std::size_t find_package_index(", "packs::PackageRecord make_offline"),
    ("void set_install_action_buttons_disabled(", "void mark_package_installed("),
    ("void on_primary_action_clicked(", "lv_obj_t* create_action_button("),
]:
    # The directory can forward-declare an action predicate before the
    # renderer. Extract its implementation, without pulling in the page.
    begin = source.rindex(start, 0, source.index(end))
    program += source[begin:source.index(end, begin)]
program += r"""
int main() {
    lv_obj_t install, remove, stale;
    s_runtime = {&install, &remove, false, false, "chosen", {{"chosen"}, {"other"}}, MainView::Detail};
    std::swap(s_runtime.packages[0], s_runtime.packages[1]);
    auto& chosen = s_runtime.packages[1];
    set_install_action_buttons_disabled(false);
    assert(install.disabled && remove.disabled);
    on_primary_action_clicked(&install);
    s_runtime.install_timer = true;
    chosen.compatible_memory_profile = false;
    set_install_action_buttons_disabled(false);
    assert(install.disabled);
    on_primary_action_clicked(&install);
    chosen.compatible_memory_profile = true;
    chosen.compatible_firmware = false;
    on_primary_action_clicked(&install);
    chosen.compatible_firmware = true;
    on_primary_action_clicked(&stale);
    on_uninstall_clicked(&remove);
    assert(!packs::installs && !packs::removals);
    on_primary_action_clicked(&install);
    assert(!s_runtime.install_was_busy && packs::installs == 1);
    packs::accept = true;
    on_primary_action_clicked(&install);
    on_primary_action_clicked(&install);
    chosen.installed = true;
    on_uninstall_clicked(&remove);
    assert(install.disabled && remove.disabled && packs::installs == 2 && !packs::removals);
    s_runtime.install_was_busy = false;
    set_install_action_buttons_disabled(false);
    assert(install.disabled && !remove.disabled);
    on_uninstall_clicked(&stale);
    on_uninstall_clicked(&remove);
    s_runtime.packages.pop_back();
    on_uninstall_clicked(&remove);
    on_primary_action_clicked(&install);
    assert(packs::removals == 1 && packs::installs == 2);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "actions.exe"
    subprocess.run([os.getenv("CXX", "g++"), "-std=c++17", "-x", "c++", "-", "-o", str(exe)],
                   input=program, text=True, check=True)
    subprocess.run([exe], check=True)
print("Extension action checks passed")

# Compile both paper layouts and the color confirmation callbacks with the
# actual offline selection interface and a recording pack service.
mono_dir = root / "modules/ui_mono/src/screens/screen_240x320"
header = (mono_dir / "screen_app_internal.h").read_text(encoding="utf8")
mono = (mono_dir / "extensions_page.cpp").read_text(encoding="utf8")
with tempfile.TemporaryDirectory() as tmp:
    out = Path(tmp)
    (out / "action.inc").write_text(
        header[header.index("enum class Action :"):header.index("};", header.index("enum class Action :")) + 2],
        encoding="utf8")
    (out / "mono.inc").write_text(mono.replace('#include "screen_app_internal.h"', ''), encoding="utf8")
    # The color callbacks contain nested Cardputer layout conditionals.
    start = source.index("void on_theme_apply(")
    end = source.index("\n}", source.index("void on_theme_open(", start)) + 2
    (out / "color.inc").write_text(
        "void show_theme(const char*);\n" +
        source[start:end] + "\n",
        encoding="utf8")
    for phone in (0, 1):
        exe = out / f"theme{phone}.exe"
        subprocess.run([os.getenv("CXX", "g++"), "-std=c++17", "-DTRAIL_MATE_THEME_RUNTIME=1",
                        f"-DTRAIL_MATE_PHONE_UI={phone}", "-I", tmp,
                        "-I", str(root / "modules/core_sys/include"),
                        "-I", str(root / "modules/ui_shared/include"),
                        str(Path(__file__).with_name("theme_ui.cpp")), "-o", str(exe)], check=True)
        subprocess.run([exe], check=True)
print("Offline theme action checks passed")
