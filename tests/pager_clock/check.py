"""Run the Pager RTC, time-source and menu timer code with isolated device ports."""
import os
from pathlib import Path
import re
import subprocess
import tempfile


here = Path(__file__).resolve().parent
root = here.parents[1]
specs = {
    "rtc": ("boards/tlora_pager/src/tlora_pager_board.cpp",
            ["static bool readPagerCalendar", "static bool readPagerUtc", "static bool restorePagerUtc",
             "static void resumePagerRtc", "void persistObservedUtc"]),
    "board": ("platform/esp/boards/src/board_runtime.cpp", ["bool applySystemTimeAndSyncBoardRtc"]),
    "app": ("platform/esp/arduino_common/src/app_context_time_sync.cpp",
            ["bool AppContext::syncCurrentEpochSeconds"]),
    "host": ("platform/esp/arduino_common/src/hostlink/hostlink_config_service.cpp",
             ["bool set_time_epoch"]),
    "clock": ("platform/esp/arduino_common/src/platform_ui_time_runtime.cpp",
              ["bool is_valid_epoch", "bool localtime_now", "bool set_utc_time"]),
    "shell": ("modules/ui_shared/src/ui/startup_shell.cpp",
              ["bool resolve_display_time", "bool format_menu_time"]),
    "menu": ("modules/ui_shared/src/ui/menu/menu_runtime.cpp",
             ["bool formatMenuTime", "void refreshTimeLabel", "void createTimers", "void init"]),
}

with tempfile.TemporaryDirectory() as work:
    out = Path(work)
    for name, (filename, entries) in specs.items():
        source = (root / filename).read_text(encoding="utf8")
        # These production methods have their outer braces at column zero.
        # Do not take forward declarations or rewrite the branches under test.
        fragments = []
        for entry in entries:
            body, = re.findall(r"^" + re.escape(entry) + r"\([^;{}]*\)\n\{.*?^\}", source, re.S | re.M)
            fragments.append(body)
        (out / (name + ".inc")).write_text("\n".join(fragments) + "\n", encoding="utf8")
    binary = out / "pager-clock"
    subprocess.run([os.getenv("CXX", "g++"), "-std=c++17", "-Wall", "-Wextra", "-Werror",
                    "-I", str(out), "-I", str(root / "modules/core_sys/include"), str(here / "clock.cpp"),
                    "-Wl,--wrap=time", "-Wl,--wrap=settimeofday", "-o", str(binary)], check=True)
    subprocess.run([binary], check=True)
