#!/usr/bin/env python3
from __future__ import annotations

from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]

APP = "apps/linux_uconsole_gtk"
PRESENTERS = (
    "src/platform/gtk/gtk_canvas_presenter.cpp",
    "src/platform/desktop/sdl_window_presenter.cpp",
    "src/targets/uconsole_main.cpp",
    "src/targets/uconsole_sdl_main.cpp",
)
SHARED_SOURCES = (
    "platform/linux/uconsole/src/uconsole_desktop_shell.cpp",
    "platform/linux/uconsole/src/uconsole_chat_workspace_model.cpp",
    "platform/linux/uconsole/src/uconsole_map_workspace_model.cpp",
)


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8", errors="ignore")


def main() -> int:
    failures: list[str] = []

    cmake_rel = f"{APP}/CMakeLists.txt"
    cmake = read(cmake_rel) if (ROOT / cmake_rel).is_file() else ""
    for token in PRESENTERS:
        if not (ROOT / APP / token).is_file() or token not in cmake:
            failures.append(f"missing uConsole target source: {token}")

    for rel in SHARED_SOURCES:
        if not (ROOT / rel).is_file() or cmake.count(rel) < 2:
            failures.append(f"GTK and SDL must both compile {rel}")

    if "src/platform/gtk/gtk_uconsole_" in cmake or any((ROOT / APP / "src/platform/gtk").glob("gtk_uconsole_*")):
        failures.append("uConsole pages and business state belong in the shared desktop shell")

    for rel in [
        "apps/linux_uconsole_gtk/packaging/trailmate-uconsole.desktop",
        "apps/linux_uconsole_gtk/packaging/trailmate-uconsole.png",
        "apps/linux_uconsole_gtk/tools/sx1262_probe.cpp",
        "apps/linux_uconsole_gtk/src/targets/uconsole_main.cpp",
    ]:
        if not (ROOT / rel).is_file():
            failures.append(f"missing restored uConsole packaging/tool file: {rel}")

    if (ROOT / "apps/linux_uconsole").exists():
        failures.append("apps/linux_uconsole/ must not be restored")

    if failures:
        for failure in failures:
            print(f"[uconsole-real-ui] {failure}")
        return 1

    print("[uconsole-real-ui] OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
