"""Exercise production ESP capability and menu code with simulated device services."""

from pathlib import Path
import configparser
import os
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
ESP = ROOT / "apps/esp32_lvgl/src"
UI = ROOT / "modules/ui_shared"
catalog = (UI / "src/ui/app_catalog_builder.cpp").read_text(encoding="utf-8")
caps = (ESP / "esp32_lvgl_catalog_capabilities.h").read_text(encoding="utf-8")
# Keep the expected feature matrix independent of ux_build_config.h.
# The last two fields are the expected optional tool pack and SSTV switch.
boards = {
    "tdeck_full": ("tdeck", "ARDUINO_T_DECK", True, False),
    "twatch_compact": ("lilygo_twatch_s3", "ARDUINO_T_WATCH_S3", False, True),
    "pager_compact_sx1262": ("tlora_pager_sx1262", "ARDUINO_LILYGO_LORA_SX1262", True, True),
    "pager_compact_lr1121": ("tlora_pager_lr1121", "ARDUINO_LILYGO_LORA_LR1121", True, True),
    "tdeck_pro_240x320_pcm512a": ("tdeck_pro_pcm512a", "TRAIL_MATE_TDECK_PRO_PCM512A", False, False),
    "tdeck_pro_240x320_a7682e": ("tdeck_pro_a7682e", "TRAIL_MATE_TDECK_PRO_A7682E", False, False),
    "tab5_touch": ("tab5", "TRAIL_MATE_ESP_BOARD_TAB5", False, True),
    "p4_tft_touch": ("t_display_p4_tft", "TRAIL_MATE_ESP_BOARD_T_DISPLAY_P4", True, True),
    "p4_amoled_touch": ("t_display_p4_amoled", "TRAIL_MATE_ESP_BOARD_T_DISPLAY_P4_AMOLED", True, True),
}
envs = configparser.ConfigParser(interpolation=None, strict=False)
envs.read(sorted((ROOT / "variants").glob("*/envs/*.ini")), encoding="utf-8")
idf_main = (ROOT / "builds/esp_idf/main/CMakeLists.txt").read_text(encoding="utf-8")
start_flags = idf_main.index('if(TRAIL_MATE_IDF_TARGET STREQUAL "tab5")\n    target_compile_definitions')
end_flags = idf_main.index("target_compile_features(", start_flags)
idf_flags = idf_main[start_flags:end_flags]


def definitions(target, idf, directory):
    if idf:
        # Evaluate the actual target conditions without configuring the SDK.
        script = directory / "flags.cmake"
        script.write_text("""
set(COMPONENT_LIB main)
function(target_compile_definitions name visibility)
    foreach(flag IN LISTS ARGN)
        message(STATUS "CAP=${flag}")
    endforeach()
endfunction()
""" + idf_flags, encoding="utf-8")
        result = subprocess.run(["cmake", f"-DTRAIL_MATE_IDF_TARGET={target}", "-P", str(script)],
                                capture_output=True, text=True, check=True)
        return re.findall(r"-- CAP=(\S+)", result.stdout)
    flags = envs[f"env:{target}"]["build_flags"]
    return re.findall(r"-D\s*((?:ARDUINO_T_|ARDUINO_LILYGO_LORA_|TRAIL_MATE_TDECK_PRO_|"
                      r"TRAIL_MATE_ENABLE_SSTV|TRAIL_MATE_MONO_SCREEN_|GAT562_NO_)\w*(?:=\d+)?)", flags)


prefix = r"""
#include <cassert>
#include <cstdint>
#include <vector>
#include "ui/app_catalog_builder.h"
#include "ui/ux_build_config.h"
#ifndef TRAIL_MATE_ENABLE_SSTV
#define TRAIL_MATE_ENABLE_SSTV 1
#endif
// CATALOG_MACROS
static_assert(TRAIL_MATE_ENABLE_SSTV == EXPECT_SSTV);
static_assert(TRAIL_MATE_ENABLE_GEOCACHING_APP == EXPECT_TOOLS);
static_assert(TRAIL_MATE_ENABLE_MUSIC_APP == EXPECT_TOOLS);
static_assert(TRAIL_MATE_ENABLE_CALCULATOR_APP == EXPECT_TOOLS);
using ui::AppScreen;
using namespace ui::app_catalog_builder;
#define APP_REG_LOG(...)
#define APP_CATALOG_LOG(...)
int mask;
AppScreen calendar, fm, tv;
namespace trailmate::apps::esp32_lvgl::arduino_agenda {
AppScreen* application(){return mask & 2048 ? &calendar : nullptr;}
auto mapMarkers(){return nullptr;}
}
namespace ui::fm { AppScreen* application(){return mask & 4096 ? &::fm : nullptr;} }
namespace ui::runtime::packs { bool is_supported(){return mask & 1024;} }
namespace platform::ui {
namespace wireless_companion { bool supported; bool is_supported(){return supported;} }
namespace device { bool gps_supported(){return mask & 1;} bool sd_ready(){return mask & 2;} }
namespace usb_support { bool is_supported(){return mask & 4;} }
namespace route_storage { bool is_supported(){return mask & 8;} }
namespace tracker { bool is_supported(){return mask & 16;} }
namespace lora { bool is_supported(){return mask & 32;} }
namespace walkie { bool is_supported(){return mask & 64;} }
namespace sstv { bool is_supported(){return mask & 128;} }
}
namespace app {
bool hasAppFacade(){return mask & 256;}
struct Config { bool mesh_protocol; Config readConfig(){return *this;} };
Config configFacade(){assert(hasAppFacade()); return {bool(mask & 512)};}
}
namespace chat::infra { bool isReticulumMeshProtocol(bool value){return value;} }
namespace sstv_page::ui::runtime { bool is_available(){return mask & 8192;} }
struct {const ui::map::MapMarkerBinding* markers;} s_map_route;
"""
checks = r"""
int main(){
    for(mask=16383;mask>=0;--mask){
        platform::ui::wireless_companion::supported=false;
        auto menu=registry::buildCatalog();
        std::vector<AppScreen*> expected;
        auto add=[&](AppScreen& screen){expected.push_back(&screen);};
#ifdef TRAIL_MATE_TDECK_PRO_A7682E
        add(s_phone_app); add(s_messages_app); add(s_mail_app);
#endif
        if(!IDF && (mask&2048)) add(calendar);
        if(mask&4096) add(fm);
        if(IDF) add(s_chat_app);
        if(mask&1){
            add(s_gps_app);
#ifndef TRAIL_MATE_ESP_BOARD_TAB5
            add(s_skyplot_app);
#endif
        }
        if(!IDF && (mask&24)) add(s_tracker_app);
        if(!IDF) add(s_chat_app);
        add(s_contacts_app); add(s_team_app);
#if EXPECT_TOOLS
        add(s_geocaching_app); add(s_calculator_app); add(s_music_app);
#endif
        if(IDF && (mask&24)) add(s_tracker_app);
        bool sstv=(mask&128) && (mask&8192) && TRAIL_MATE_ENABLE_SSTV;
        if(!IDF && sstv) add(s_sstv_app);
        if(mask&32){
#if TRAIL_MATE_USE_MONO_SCREEN_240X320
            add(s_pro_protocol_probe_app);
#else
            add(s_energy_sweep_app);
#endif
        }
        if(mask&64) add(s_walkie_app);
        if((mask&6)==6) add(s_usb_app);
        if(IDF && sstv) add(s_sstv_app);
        if(!IDF || (mask&1024)) add(s_extensions_app);
        if((mask&768)==768) add(s_network_app);
#ifdef TRAIL_MATE_TDECK_PRO_A7682E
        add(s_pro_cellular_app);
#endif
#if defined(ARDUINO_T_LORA_PAGER) || defined(TRAIL_MATE_ESP_BOARD_T_DISPLAY_P4)
        add(s_power_off_app);
#endif
        add(s_setting_app);
        assert(ui::catalogCount(menu)==expected.size());
        for(size_t i=0;i<expected.size();++i) assert(ui::catalogAt(menu,i)==expected[i]);
        for(size_t i=expected.size();i<kMaxMenuApps;++i) assert(!s_apps[i]);
        assert(!ui::catalogAt(menu,expected.size()));
#if IDF
        platform::ui::wireless_companion::supported=true;
        menu=registry::buildCatalog();
        assert(ui::catalogCount(menu)==expected.size()+1);
        assert(ui::catalogAt(menu,expected.size())==&registry::s_companion_app);
        assert(!ui::catalogAt(menu,expected.size()+1));
#endif
    }
    mask=0;
    auto flags=registry::buildFeatureFlags();
    flags.calendar_app=nullptr;
    flags.television_app=&tv;
    flags.fm_radio_app=&calendar;
    auto menu=build(flags);
    size_t offset=0;
#ifdef TRAIL_MATE_TDECK_PRO_A7682E
    offset=3;
#endif
    assert(ui::catalogAt(menu,offset)==&tv && ui::catalogAt(menu,offset+1)==&calendar);
}
"""
board_conditions = catalog[catalog.index("#if defined(ARDUINO_T_DECK_PRO) || defined(TRAIL_MATE_MONO_SCREEN_240X320)"):catalog.index("#if TRAIL_MATE_USE_MONO_SCREEN_240X320")]
prefix = prefix.replace("// CATALOG_MACROS", board_conditions)
prefix += caps[caps.index("namespace trailmate"):]
prefix += catalog[catalog.index("constexpr size_t kMaxMenuApps"):catalog.index("#define APP_CATALOG_LOG")]
prefix += catalog[catalog.index("#if defined(TRAIL_MATE_ESP_BOARD_TAB5)"):catalog.index("void request_menu_exit")]
prefix += "namespace {\n"
for name in sorted(set(re.findall(r"add\(&(\w+)\)", catalog))):
    prefix += f"AppScreen {name};\n"
prefix += catalog[catalog.index("AppScreen* s_apps["):]
with tempfile.TemporaryDirectory() as tmp:
    directory = Path(tmp)
    (directory / "ui").mkdir()
    (directory / "ui/app_screen.h").write_text("namespace ui {struct AppScreen {};}", encoding="utf-8")
    for case, (target, required, tools, sstv) in boards.items():
        idf = case.startswith(("tab5", "p4"))
        framework = "idf" if idf else "arduino"
        registry = (ESP / f"esp32_lvgl_{framework}_app_registry.cpp").read_text(encoding="utf-8")
        start = "struct IdfCatalogState" if idf else "ui::app_catalog_builder::FeatureFlags buildFeatureFlags"
        source = prefix + "\nnamespace registry { AppScreen s_companion_app;\n"
        source += registry[registry.index(start):registry.index("} // namespace", registry.index(start))]
        source += "}\n" + checks
        exe = directory / "catalog.exe"
        defines = definitions(target, idf, directory)
        if required not in {entry.split("=")[0] for entry in defines}:
            raise SystemExit(f"{case} does not define {required}")
        flags = defines + ["ESP_PLATFORM", f"IDF={int(idf)}", f"EXPECT_TOOLS={int(tools)}",
                           f"EXPECT_SSTV={int(sstv)}"]
        subprocess.run([os.getenv("CXX", "g++"), "-std=c++17", "-I", tmp, "-I", str(UI / "include"),
                        *["-D"+d for d in flags], "-x", "c++", "-", "-o", str(exe)],
                       input=source, text=True, check=True)
        subprocess.run([exe], check=True)
        print(case, "16384 capability combinations passed")
