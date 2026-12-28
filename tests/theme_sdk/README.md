# Offline SDK with API 3.0 and 3.1 presentations

Start with the [author workflow](../../themes/README.md#create-a-theme-with-an-ai-assistant) and [field reference](../../themes/DESIGN.md). The shared 3.0 layout registry remains stable. Inspect `capabilities.json` for the appearance-specific API, supported profile IDs, design fields, native logo geometry and available versus installed flags.

Generate the SDK from a trusted checkout and compare every byte with the current source. Use Python 3.10 or newer and a dedicated output directory. The reader test uses a C++17 compiler named `c++`.

```sh
python -B scripts/theme_sdk.py --out .codex-build/theme-sdk/3.0
python -B scripts/theme_sdk.py --verify .codex-build/theme-sdk/3.0
python -B -m unittest discover -s tests/theme_sdk -v
```

## Using an export

Each target has an exact `index_directory` and an `sd_hardware` flag. The Watch S3 supports the renderer contract and the factory tree. Its physical board lacks an SD slot. Use the simulated shared-card tests for that profile. The Watch firmware omits the removable theme menu.

1. Find the firmware target in `targets.json`. Its numeric ID determines the mask bit in `capabilities.json`. Its profile contract digest must match the release metadata. Targets that share a profile use the same renderer contract.
2. Cover every ID in that profile's `required_routes` using the exact name from `routes.json`. Keep each fixed slot and each group intact. A `Fixed` route accepts only `"native"`. See the [layout examples](../../themes/layouts/README.md).
3. Check `slots.json` for mandatory IDs, scoped to the route. Only the pairs in `actions.json` can change internal order. C++ intent values are specific to their declaring type and build. For example, Cancel has different ordinals on the watch and standard composers. The SDK never binds a callback.
4. Use the SD geometry and binary header in `assets.json`. Each RGB565A8 image has a 12-byte header, a little-endian RGB565 plane, and a separate 8-bit alpha plane. The 90 × 59 SD logo fits the 16 KiB image limit. Factory geometry is recorded separately. Use the exact palette names, ink limits and contrast requirements in `tokens.json`.
5. Read `route-test-fixtures.bin` with the offsets and lengths in `targets.json`. It contains complete raw TMTB v2 files for both shipped themes on each profile. Each file includes the layout contract digest, an 80-byte header and 12-byte route entries containing primary and alternate layouts.

The export has three different integrity checks. The layout digest covers the route registry and layout bounds. The profile digest also covers the profile name, token and asset vocabularies. The `contract.sha256` manifest covers the eight exported data files. Anyone able to modify the SDK can recompute that manifest. Use `--verify` with a trusted checkout to detect a rewritten file and manifest together. A signed release receipt is verified independently by the installer.

## Scope

The AppCatalog table lists declared screen descriptors before build flags or hardware availability checks. A required layout does not guarantee an installed device exposes that page. The registry provides the group IDs and explicit action pairs. It does not publish a complete action, risk, focus, state or widget matrix for every callback. Those decisions remain in firmware. The tests cover layout records, index size, state and receipt formats, and local export consistency. Hardware timing, memory peaks, power use and remote distribution remain unverified.
