# Signed color theme comparison

This host test runs production LVGL views and the production theme reader with
the simulator's local application data. Each process reads a private copy of
the test media. The factory process starts without a card and inserts it after
boot. The other process starts with an active, signed SD release declaring
`"appearance":"native"`. Both processes use the same binary for that profile.

Use Linux, CMake, Ninja, a C++17 compiler with GNU linker wrapping, libpng,
mbedcrypto and the Python dependencies for the theme SDK. Run these commands
from the repository root. Use a fresh path for the generated test releases.

```sh
proof="$PWD/.codex-build/color-proof"
python3 tests/theme_parity/prepare.py "$proof/media"
cmake -G Ninja -S tests/theme_parity/color -B "$proof/build" \
  -DPARITY_MEDIA="$proof/media"
cmake --build "$proof/build" --parallel 5 --target \
  tdeck_full_proof twatch_compact_proof pager_compact_sx1262_proof \
  pager_compact_lr1121_proof tab5_touch_proof p4_tft_touch_proof p4_amoled_touch_proof
python3 tests/theme_parity/color/compare.py --build "$proof/build" \
  --media "$proof/media" --out "$proof/frames"
python3 tests/theme_parity/color/lifecycle.py --build "$proof/build" \
  --media "$proof/media" --out "$proof/lifecycle"
```

For local source dependencies, set `LVGL_SOURCE_DIR`, `NANOPB_SOURCE_DIR`
and `FETCHCONTENT_SOURCE_DIR_TRAILMATE_TMAP` at configuration time. The host
simulator uses LVGL 9.4. To narrow reproduction, build just the corresponding
target and add e.g. `--profiles tdeck_full --only 1 2 4` to `compare.py`.

## Results

- `observations.json` contains the profile, SDK route, state, dimensions,
  SHA-256 of the complete RGB565 buffers and the pixel difference count.
  The relative `path` field points to the two PNG files and process logs.
- A route lookup trace checks which page adapters ran. Fixed navigation
  exercises the launcher and its shortcut overlay. Watch chat lookups pass
  through the production profile remapping.
- The active theme name changes in the Extensions UI. The test records the
  full original frames, checks all differences against the actual bounds
  of the active label, then renders an additional control with the same
  title in both processes. This control must match byte for byte.
- `errors.json` records failed acquisitions. `unreached.json` lists routes
  outside the observed set, including the separate compact shell tests.
  The color implementations stop recording and control USB directly. They
  have no standalone views for the reserved `tracker.confirm_stop` and
  `usb_storage.confirm` entries.
- `lifecycle.py` starts with a single signed offer on a fresh card and taps
  actual T-Deck menu controls. Three process launches cover installation,
  cancellation, activation after restart, returning to Default and removing
  the installed entry. It verifies persisted state and retained release files,
  and writes transition PNGs and a `lifecycle.json` receipt.

These tests cover the named simulator states. They use demo services,
including demo location and radio observations. They do not measure device
RAM, timing, storage throughput, input drivers or power. The Watch removable
media fixture is a host-only exercise.
