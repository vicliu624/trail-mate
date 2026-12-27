# Tool page layout tests

Run on a Linux host with CMake, Ninja, Python 3.10 or newer and a C++17 compiler from the repository root.

```sh
cmake -S tests/theme_tools -B .codex-build/theme-tools -G Ninja
cmake --build .codex-build/theme-tools --target trailmate_tdeck
ctest --test-dir .codex-build/theme-tools --output-on-failure
```

To use local sources, pass absolute paths for `LVGL_SOURCE_DIR`, `NANOPB_SOURCE_DIR` and `FETCHCONTENT_SOURCE_DIR_TRAILMATE_TMAP` at configuration time. The native harness reuses the web simulator's source list, preview services and LVGL display. It builds the T-Deck adapter once and exercises both 320 × 240 and 480 × 222 display geometries.

The tests inject native layouts and both directions at gaps 0 and 8. They click real widgets, check slot boundaries, exercise route overlays, cancel the protocol and shutdown dialogs, and verify that showing C6 settings does not enter download mode. The map and protocol tests use in-memory inputs. They compile the production translation units inside dedicated fixtures to access private view state without adding test-only APIs to the firmware.

The non-native cases load each device's compiled Term palette through the production LVGL draw wrappers. They check the GNSS title spans and sample RGB565 pixels at the centers of eight sky plot swatches and two simulated audio meters.

This suite measures host behavior. Board input drivers, radio operation, power draw, storage latency and memory peaks require separate hardware validation.
