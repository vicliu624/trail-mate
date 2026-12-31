# Trail Mate offline themes

For **T-Display CM0, uConsole and Cardputer Zero on Linux**, use the
[Linux authoring, packaging and installation guide](LINUX.md).
The ESP commands below produce different packages and storage layouts.

## Editable projects

| Collection | Source |
| --- | --- |
| Factory | [Default](factory/builtin.default/) |
| Official | [Term](official/trailmate.term/) |
| [Community](community/) | [Bluegum Picnic](community/bluegum.picnic/) · [Grove Quest](community/grove.quest/) · [Wasteland RAD-09](community/wasteland.rad09/) · [Dispatch 950 for Pager](community/dispatch.950/) |

Each community directory contains its own profiles, editable PNGs, preview and build instructions. Check or pack the numbered PNG directory directly with Pillow. A separate conversion step is optional. Use one image format per directory.

After exporting the SDK, look up the exact `profile` in `targets.json`. Its `interaction_routes` object lists only valid page choices for that board. For example, Tab5 supports `node_info.summary` but omits the calculator, player and geocaching list. A missing choice cannot be enabled by borrowing a page from another profile.

**Author a third-party extension** using the [command-line workflow](#create-a-theme-with-an-ai-assistant), [field reference](DESIGN.md) or [Chinese author guide](../docs/locales/zh-Hans/ui-theme-extension/21-AI-制作第三方主题扩展.md). Use a checkout with the same capabilities as the target firmware. Open **Extensions → Theme** and select **Installed** or **Uninstalled**. Language packs use the same two groups in their own section. Map creation opens directly on supported devices.

## Create a theme with an AI assistant

Start by choosing how the user will navigate the launcher. For a custom theme, `init --menu rail` gives a horizontal strip, `--menu pages` gives a paged inventory and `--menu list` gives a command list. All three require API 3.2. Omit `--menu` for a 3.1 grid. See the [interaction reference](DESIGN.md#choose-how-the-user-finds-an-application) and [route-by-route review](../docs/engineering/theme-interaction-audit.md).

Use Python 3.10+ and install `cryptography`. PNG import also requires Pillow. Run from the checkout root. Use fresh output paths.

```sh
python -B scripts/theme_sdk.py --out .codex-build/author-sdk
python -B scripts/theme_sdk.py --verify .codex-build/author-sdk
python -B scripts/theme_author.py init --id example.ridge --version 1.0.0 --profile tdeck_full --appearance custom --out .codex-build/ridge
python -B scripts/theme_author.py check .codex-build/ridge
```

Give the assistant the exported SDK, the field reference, the intended boards, the visual direction and this brief.

> Build an installable Trail Mate extension using only the data contract. Keep the complete profile-specific route map. Explicitly choose native, console or custom. Supply both layout variants. Design focus and press feedback, menu scrolling, map controls, conversation direction, failure and verification states. Preserve every action, warning and input path. Describe each inherited route and asset. Include editable JSON, source art and rights, deterministic conversion commands, the check report and the offline offer and uninstall instructions. List any unmet request with its target and route. Keep signing credentials outside the project. Never add theme-specific firmware branches. Distinguish host checks, rendered comparisons and physical measurements.

Repeat `--profile` for compatible targets sharing the same artwork. Use `--appearance native` for a factory replica with a new ID. Read the [field reference](DESIGN.md) before changing styles. The optional importer accepts flat, exact-size numbered PNGs and a custom 64×64 hero. Supply the same converted directory to the release packer.

```sh
python -B scripts/theme_author.py png --appearance custom --input .codex-build/ridge/art --out .codex-build/ridge/converted
python -B scripts/theme_author.py check .codex-build/ridge --images .codex-build/ridge/converted --require-all-images
```

The check uses an ephemeral key and temporary storage. It reports inherited slots, package sizes and layout digests, exercises both selections and removes its fixtures. Omit `--require-all-images` when intentionally inheriting art. No release private key is needed for author checks.

## Existing visual references

[Compare Default and Term offline](index.html) in 40 three-way comparisons and five two-way comparisons. Select **List vs Grid** to compare the same Term assets with two layouts. Select a screen to enlarge it or use the [icon inspector](index.html#art) to inspect the 39 icons and [full asset sheet](previews/icons-compare.png). The T-Deck launcher uses the production grid, icon loader and top bar with a sample catalogue and simulated values. The map, chat, settings and Extensions views use the native preview services. Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright) from the [local fixture](../tools/web_simulator/data/ATTRIBUTION.md). Panel contrast, refresh cost and power still require device measurements.

The runtime is enabled when building with a verified factory volume and a release public key. The ordinary build still works with devices that lack a factory theme volume. The offline target uses the native Trail Mate page controllers, UIs and input contracts. Theme authors can arrange approved slot groups, set grid dimensions and spacing, change action order, set ten palette tokens and supply 40 shared image slots. It cannot execute code, replace a confirmation handler, change routes or add a widget type.

- `factory/builtin.default/profiles/<profile>/theme.json` defines the factory presentation.
- `official/trailmate.term/profiles/<profile>/theme.json` defines the console presentation.
- [Profile compiler](../scripts/theme_profiles.py) fixes wire IDs and RGB or binary ink policy. [Image compiler](../scripts/theme_assets.py) extracts the existing RGB565A8 maps and generates phosphor artwork. [Bundle tool](../scripts/theme_bundle.py) owns the canonical archive, integrity metadata and offline card operations.
- [Firmware generator](../scripts/theme_firmware.py) binds trusted factory files, the public key, the exact device profile and its contract. Adding a compatible SD release never changes the signed build header. The [SDK export](../tests/theme_sdk/README.md) describes the required slots, actions, target mappings, image geometry and limits.

Term maps standard LVGL draw descriptors to a phosphor palette and square panels. It preserves the existing fonts, controls and actions. E-paper keeps binary ink and adds numbered pages, command hints and a prompt. Custom drawing, maps and native widgets can retain their own colors. The [v3 layout authoring guide](layouts/README.md) describes the editable routes, mandatory groups, limits and layout compiler. The two Term layouts occupy the same package and share all image assets.

## Produce a signed factory tree and an initial release

Use Python 3.10+ with `cryptography` in the environment that runs the build scripts. Keep the Ed25519 private PEM outside the checkout, build directory and card. Use a new output directory. Example for T-Deck in PowerShell (the public and private PEM paths are supplied by the build owner).

```powershell
python -B scripts/theme_bundle.py sign --profile tdeck_full --private-key $PrivatePem --out .codex-build/signed-theme
$env:TRAIL_MATE_THEME_PAIR = (Resolve-Path .codex-build/signed-theme).Path
$env:TRAIL_MATE_THEME_PUBLIC_KEY = (Resolve-Path $PublicPem).Path
$pair = Join-Path $env:TRAIL_MATE_THEME_PAIR tdeck_full
$archive = Join-Path $pair trailmate.term-3.0.0-tdeck_full.tmt
python -B scripts/theme_bundle.py verify --profile tdeck_full --public-key $PublicPem --archive $archive
python -B scripts/theme_bundle.py verify-factory --profile tdeck_full --public-key $PublicPem --root "$pair/ffat"
pio run -e tdeck
```

For ESP-IDF pass `-DTRAIL_MATE_THEME_PAIR=<absolute output root>` and `-DTRAIL_MATE_THEME_PUBLIC_KEY=<absolute public PEM>` when configuring a separate build directory with the matching `TRAIL_MATE_IDF_TARGET`. Reconfigure when the factory, key or API changes. The signed build can be created with the SD directory entirely absent. Do not publish development output.

Using the IDF 5.5.4 environment, generate a wear-levelled factory image for a blank factory device only.

```powershell
python -B scripts/theme_assets.py build-ffat-image --root "$pair/ffat" --out "$pair/factory.bin"
```

**Never overwrite an in-use FFat volume with a blank image.** It may hold chat, agenda, settings and language data. On existing devices preserve a verified backup and use a maintenance environment to install just the matching `trailmate/factory` subtree, with an application rollback plan. No automatic migration, format or remote OTA pairing is performed here. Recover an unavailable or incompatible factory root using matching files and a restart.

## Build another release independently

Copy the JSON for the exact profile, change `theme` to a unique lower-case ID such as `ridge.night` and set `version` to `1.0.0`. Keep the full route set and the ten tokens. An optional image directory supplies replacements named `1.bin` through `40.bin` with the [SDK](../tests/theme_sdk/README.md) geometry. Native inherits factory artwork. Custom and console inherit Term artwork. Keep keys with the signing operator. Only an archive signed with the trusted key can be selected.

```powershell
python -B scripts/theme_sdk.py --out .codex-build/theme-sdk
python -B scripts/theme_sdk.py --verify .codex-build/theme-sdk
python -B scripts/theme_bundle.py pack --source ridge.json --profile tdeck_full --private-key $PrivatePem --out .codex-build/releases
$archive = ".codex-build/releases/ridge.night-1.0.0-tdeck_full.tmt"
```

For a release with custom assets, add `--images <directory>` to `pack`. Signed bundles are data-only. ZIP members, hashes, header sizes, selector values, permitted groups, tokens and target compatibility are checked before offline writes. Installing a signed bundle does not require the original artwork or its author's JSON.

## Offline installation and recovery

Check `sd_hardware` and the exact profile in the SDK before choosing a device. T-Watch S3 has no physical SD slot. The production Watch UI omits the SD theme entry and uses the FFat factory files. Watch card tests use simulated media.

Stop device access and use an exclusively mounted SD card. Verify the card root and target profile. For device-managed installation run the following command.

```powershell
python -B scripts/theme_bundle.py offer --profile tdeck_full --public-key $PublicPem --archive $archive --sd $CardRoot
```

The host verifies and expands the archive. Copying a raw archive alone is insufficient. Open **Extensions → Theme → Uninstalled**. Browse to the available release, choose **Install** and confirm. Installation leaves the active choice unchanged. Choose **Use theme** or **Apply** to schedule a restart selection. To uninstall a protected release, select **Use Default** on the selected release and restart. Return to the release and confirm **Uninstall**. The device retains the payload as available offline, with activation blocked until installation. Use the host uninstall command to reclaim storage.

For direct host installation without the available step, use the following alternative.

```powershell
python -B scripts/theme_bundle.py install --profile tdeck_full --public-key $PublicPem --archive $archive --sd $CardRoot
```

Installation preserves the current selection. Run `python -B scripts/theme_bundle.py list --profile tdeck_full --sd $CardRoot` to inspect the T-Deck library. On color devices open **Extensions → Theme → Installed**.

- On a Pager with the signed library, open a row by ID and version. In the native review screen, **A / D**, the left and right arrows and the bottom bar move between releases in the same group. **Layout A** and **Layout B** preview the two dashboard arrangements of an installed release. The miniature samples the package's palette and icons. **Back** returns to the last row. Browsing and previewing leave **Next** unchanged. Choose **Use theme** to save the displayed layout for restart. A theme that supplies its own review screen retains its authored controls.
- On other color devices use **Menu → Previous / Next**, then **Use theme**. API 3.1 and 3.2 offer **Layout A** and **Layout B**. Console uses **Use List** and **Use Grid**. On Pro use **Theme → Installed**, **Prev / Next** and **Apply**.

Check **Active** and **Next** before restarting. **Use Default** selects the factory tree. A single installed theme can still offer two layouts.

Use `update` for a strictly newer release of an installed ID. It remains inactive. The same arguments as `install` work with `activate`, `activate-grid`, `rollback` (supply the previous archive), `repair` and `uninstall`. The previous committed release is retained while a new choice awaits verification. Use `restore --profile tdeck_full --sd $CardRoot` for a local factory selection. Confirm that a backup exists before servicing a card. Repair refuses unrelated entries or modified payloads and can restore missing files whose ownership is verifiable.

Every profile has a separate `trailmate/packs/index/<profile>/` directory with two TMIX slots and two TMTS slots. One SD card can hold all nine variants, even for the same ID and version. Device browsing validates profile, API, contract, limits and signed receipt before counting or showing a row. An incompatible target cannot appear in the preview, count or navigation. The ordinary language, font and IME catalog rejects theme packages. The table in [targets.json](../tests/theme_sdk/README.md) maps firmware environments to exact capabilities, including the two different Pager radios, Pro models and P4 displays.

No SD, incompatible payload or an unreadable selection leaves the verified factory theme available. Losing SD while Term is active retires the card provider at the next refresh. Reinsert and restart to validate again. A broken factory theme enters the firmware recovery screen. Never use a Term card to repair FFat.

## Development and tests

```sh
python3 -B scripts/theme_layout.py
python3 -B scripts/theme_profiles.py
python3 -B scripts/theme_bundle.py fixture --out .codex-build/fixture
python3 -B tests/theme/test_profiles.py
python3 -B tests/theme_assets/test_assets.py
python3 -B -m unittest discover -s tests/theme_bundle
python3 -B -m unittest discover -s tests/theme_sdk
python3 -B tests/theme_store/check.py
python3 -B tests/theme_integration/check.py --signed --lvgl-dir .pio/libdeps/tdeck/lvgl --build .codex-build/theme-integration
python3 -B tests/theme_integration/shared_card.py --lvgl-dir .pio/libdeps/tdeck/lvgl --build .codex-build/theme-integration
```

Only the explicit development build accepts the exact repository fixture. Set `TRAIL_MATE_THEME_PAIR` to the absolute fixture root and `TRAIL_MATE_THEME_DEV=1` instead of a public key. The compiler regenerates the reference locally before pinning. A fixture is not a signed archive. The store test uses Linux C++17, OpenSSL and sanitizers. Integration requires CMake, Ninja, LVGL 9.4 and mbedTLS development headers. Set `TRAIL_MATE_THEME_PREVIEW=ON` in the [geocaching host test](../modules/ui_shared/tests/geocaching/CMakeLists.txt) for paired render captures.

Signed builds read TMTB v2 with an 80-byte header and 12-byte entries. The API and capability contract are 3.0. A 256-byte factory header and a bounded packed asset stream belong to FFat. Each SD release carries a 320-byte Ed25519 receipt covering its identity, contract and four payload roots. The asset index authenticates the 40 images. A TMIX snapshot has a 32-byte header and 8 or 16 fixed 256-byte slots. The two 84-byte TMTS records contain the generation and exact current and previous references. Each reference binds the ID, version, archive, layout and asset-index hashes. No ZIP parser or executable extensions run in the theme loader. Older v1 and v2 cards require fresh compatible packages. The explicit unsigned development fixture keeps its separate 288-byte TMIX and 48-byte selection format.

The [FFat measurement](../tests/theme_assets/measure_ffat.py) checks allocated clusters in the generated 4 KiB-cluster image. A 16 KiB-cluster volume can consume considerably more space. Measure the actual filesystem before migration. Board latency, energy, memory peaks, power-cut behavior, remote distribution and production key management remain release gates.
