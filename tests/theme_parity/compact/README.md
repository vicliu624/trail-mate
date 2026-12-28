# Native theme parity on LVGL

This Linux host test starts each case in separate processes for factory FFat and an activated, signed `author.mirror` release on SD. Both runs use the compiled firmware trust header, production theme runtime, file decoder, draw hooks and page sources. Each case gets a private copy of its storage. Device and sensor data come from test ports or the web simulator. No board, modem, external catalog or release key is required.

The common shell runs at the nine display sizes. It includes the touch-input fixture and calls the production widgets directly. The watch test covers watch-specific chat and Morse views. The portrait tests exercise both launcher variants, cellular controls on A7682E, the Mono dispatcher, cached OSM map tiles, app-scoped options and the catalog's shared settings entry. The service ports use deterministic data. These captures establish host rendering equivalence. They do not measure hardware costs or prove every control is exposed by each device.

## Run

Use Linux, CMake 3.20 or newer, Ninja, GCC with GNU ld, Python 3, the SDK's Python dependencies, libpng and mbedTLS development headers. Set `LVGL_DIR` to the LVGL 9.4 source and `TMAP_DIR` to the repository-pinned tmap checkout. From the repository root, use a new temporary folder for signed fixtures.

```sh
work=$(mktemp -d)
python3 tests/theme_parity/prepare.py "$work/pairs"
cmake -S tests/theme_parity/compact -B "$work/build" -G Ninja \
  -DLVGL_DIR="$LVGL_DIR" -DPAIRS="$work/pairs" \
  -DFETCHCONTENT_SOURCE_DIR_TRAILMATE_TMAP="$TMAP_DIR"
cmake --build "$work/build" --target compact_parity --parallel 5
python3 tests/theme_parity/compact/compare.py --build "$work/build" \
  --pairs "$work/pairs" --out "$work/results"
```

Use `--only shell watch launcher cellular mono settings` with a subset of those fixture names for focused runs. Compile again after changing the pinned theme pairs.

## Read the results

- `compact.json` compares the RGB565 buffers byte for byte. Each row records frame hashes, the changed pixel count, the SDK route and relative PNG paths. Presentation PNGs for the paper variants use the panel's monochrome threshold. The map fixtures reuse the bundled [attributed simulator data](../../../tools/web_simulator/data/ATTRIBUTION.md).
- `identity.json` records the expected change from unavailable SD media and Default to the signed release. The separate preview and restore equality checks hold the review metadata, selection label and layout label constant while preserving the renderer and real theme provider for each boot.
- The fixed SDK slots `tracker.confirm_stop` and `usb_storage.confirm` have no portrait confirmation dialogs in the current production adapters. The screens dispatch directly through the feature ports. The PCM512A profile does not instantiate the A7682E modem's `cellular.status` page. No image is synthesized for these missing surfaces.
