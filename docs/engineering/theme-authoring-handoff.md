# Theme authoring and installation handoff

Base revision `2ee6d6bbfca296265c2f80f3dcd3be645d7c5ac4`. This is a follow-up to the [original integration review](theme-integration-review.md). The branch is `codex/theme-authoring`. Integration into main remains with the repository coordinator.

## Acceptance intent

Third parties should be able to instruct an AI to create a complete, editable data extension. The user explicitly excluded a visual authoring tool. An independently named release must reproduce the factory presentation with the same public contract and real SD images. Every reachable surface needs comparison, including inputs, failure states, overlays and subpages. Do not count a registry entry, a synthetic layout or a fallback to factory as a rendering pass.

The three author tasks requested control over the scrolling launcher, fixed focus details, separate illustration or focused icon, widget dock, focus decoration, message geometry and metadata, delivery and verification states, and independent map chrome. Their follow-up identified incorrect map button inheritance, illegible location labels and a misleading empty package list. The shared implementation addresses these without firmware checks against author names or IDs. The three 1.1.0 projects remain separately owned.

## User and author contract

- Read [the author workflow](../../themes/README.md), [field reference](../../themes/DESIGN.md) and [Chinese AI guide](../locales/zh-Hans/ui-theme-extension/21-AI-制作第三方主题扩展.md). The author tool creates complete per-profile sources, converts optional numbered PNGs and simulates the host lifecycle with no release secret.
- Keep storage, appearance, layout and content separate. API 3.0 console releases retain the old behavior. API 3.1 native supports the nine reader profiles and the original tiled 243 × 160 logo. Custom supports six standard color profiles. Watch has no physical SD slot. Do not advertise card installation on Watch.
- Use a trusted signer for each target. The host verifies and expands an archive with `offer`. Only compatible releases appear under Extensions → Theme. Choose Uninstalled for offers and Installed for local releases. Installation and removal use explicit confirmation. Activation or changing List/Grid is a separate next-boot choice. Return to Default and restart before removing a protected release. Removal returns it to the offline available state. Host uninstall reclaims files. Device firmware does not import raw ZIPs.
- No author code, callbacks or business logic run in the theme. Input, focus, permissions, recovery and warning semantics remain firmware-owned. Never distribute the generated test pairs as release builds.

## Reproduction

Run the Python bundle, SDK and source checks in an environment with cryptography, Pillow and the ESP-IDF FAT image dependencies. The runtime, screenshot and store tests use Linux. See [color](../../tests/theme_parity/color/README.md) and [compact](../../tests/theme_parity/compact/README.md) for the real renderer builds and test fixture limitations.

```sh
python -B -m unittest discover -s tests/theme_bundle
python -B -m unittest discover -s tests/theme_sdk
python -B -m unittest discover -s tests/theme
python -B tests/extension_actions/check.py
python -B tools/validate_locale_packs.py
python3 -B tests/theme_store/check.py
python3 -B tests/theme_integration/check.py --signed --lvgl-dir "$LVGL_DIR" --build "$work/runtime"
python3 -B tests/theme_integration/shared_card.py --lvgl-dir "$LVGL_DIR" --build "$work/runtime"
python3 -B tests/theme_parity/runtime.py --lvgl-dir "$LVGL_DIR" --build "$work/runtime"
python3 -B tests/theme_parity/report.py --color "$proof/frames" --compact "$work/results" --out "$work/audit"
```

Repeat `--author /path/to/profiles /path/to/images` on the runtime command to exercise independently owned custom sources with a disposable common trust pair. The report command requires Pillow and NumPy. It independently checks the stored PNGs against raw frame hashes. The monochrome display check uses the archived RGB565 buffers and validates the thresholded previews separately.

## API 3.2 follow-up

The original user rejected themes that only change color, chrome or the launcher. Test a task with the same palette and the same data in all three modes. The [interaction audit](theme-interaction-audit.md) identifies 41 input routes including the launcher, 17 placement-only routes and four fixed contracts across six color targets. Read the exported route choices before generating JSON. Older builds with a smaller 3.2 mode table will reject newly assigned nonzero modes. Integrate the SDK and firmware readers together.

Run the [color recipes](../../tests/theme_parity/color/README.md) on fresh media. Check 246 T-Deck sequences, including six isolated category cases, and 960 Pager sequences. The separate T-Deck isolation suite enables each of 13 inputs alone, with three choices each. The chooser displays the active slot and pending selection. Compare its three modes under a common test name within each slot. Restore, preview and activation remain independent. Select an activation interaction to require a cancel-first review for both the primary selection action and the layout menu.

The `choice_layout` field separates positioning from input on two option lists. Use all 180 combinations in `combinations.py`. Flow width 1 preserves the previous pairing. Values 2, 3 and 4 select reference, tiles or list only in an interactive flow on those two routes. Keep the firmware reader, offline package validator and compiler in sync. The three field routes cover the masked editor, ordinary text and SSID. USB and radio inputs browse existing service data. Verify the PTT release, cancellation, error and receiver stop paths after any integration change.

[Community projects](../../themes/community/) include editable PNGs and complete JSON per compatible target. Test Bluegum Picnic 1.3.9, Grove Quest 1.3.8 and Wasteland RAD-09 1.4.9 on six profiles. Dispatch 950 1.1.5 supports only the two Pager profiles. The four projects account for 1,520 real-package host input sequences across 40 routes and both slots on T-Deck and Pager, plus 2,914 static captures across six targets. Tab5 omits Music, Geocaching and Calculator. Check the native replica lifecycle on all nine profiles. The six color targets have 437 frame pairs. Match 419 exactly and validate the active release label in the other 18 with a second run using identical labels. The signed T-Deck lifecycle spans three fresh processes. No real wireless message, photo load, firmware install or hardware input is implied.

On the new host binaries the previous 468fcd58 signed releases reproduced all 2,914 archived static captures and all 1,292 input sequences. The updated examples intentionally change the alternate choice layouts and the release name on theme screens. Keep that comparison separate from the previous-package replay. Synthetic password fields are redacted in parity logs. The browser's live editing bridge still accepts the current value in memory.

The signed T-Deck image measured 4,875,168 bytes with 1,416,288 bytes of OTA space remaining. It grew by 5,728 bytes from the preceding 468fcd58 build and remains 223,040 bytes below the original ordinary build. Static RAM stayed at 97,876 bytes, IRAM at 72,283 bytes and the active directory at 92 bytes. Modal controls, directory tools and draft previews allocate temporary objects. Device peak heap, power and latency remain open. The following evidence and budget table describe the earlier API 3.1 checkpoint.

## Original host evidence

- 31 bundle and author tests, 5 SDK tests, 5 profile tests, the locale validator, extension action harness, nine-profile store fault tests, signed LVGL runtime tests and mixed-card isolation passed.
- All nine fresh native releases passed boot, directory and asset checks, including all 40 image slots, scaled image comparisons, media loss, deliberately truncated logo and layout, and installation through removal. A separate native palette edit changed live pixels without changing the panel radius. The tested firmware trust header preceded the new releases.
- Each of Bluegum Picnic, Grove Quest and Wasteland RAD-09 passed the signed host lifecycle on all six supported profiles. These checks rebuilt the author sources under a temporary shared signer. The custom hero was compared against the raw signed pixels. Each author independently confirmed the map and extension UX fixes.
- 961 frame pairs from 952 distinct profile/route/state combinations. 938 were byte-identical. 21 color pairs differed inside the active theme label only and matched with identical label content. Two live paper comparisons intentionally differ in card state and release identity. Separate paper controls hold those inputs constant. The corpus contains 679 distinct factory frame hashes. It covers 491 of 510 registered profile/route combinations. The two fixed reservations `tracker.confirm_stop` and `usb_storage.confirm` have no dedicated dialog on any of the nine paths. PCM512A has no A7682E `cellular.status` view. No claim is made that every possible input, language or hardware state has been simulated.
- The T-Deck pointer test used 15 taps and three independent processes for offer, cancel, install, activate, restore and uninstall. All 52 signed files remained byte-identical on the card. The paper action harness covers the two controller layouts. Neither result is a physical touch or power-loss test.

## Resource gate and integration risks

The final opt-in T-Deck PlatformIO build succeeded without upload. The ELF layout directory is 92 bytes, down from 180 in the first authoring build. It retains one packed byte per route. The prior reference values are from the original integration review. All values below are bytes.

| Measurement | Original ordinary firmware | Previously reviewed opt-in | Authoring candidate |
| --- | ---: | ---: | ---: |
| Internal static RAM | 98,040 | 97,824 | 97,876 |
| Actual application image | 5,098,208 | 4,749,456 | 4,765,200 |
| OTA space left | 1,193,248 | 1,542,000 | 1,526,256 |

The candidate remains 164 B and 333,008 B below the original ordinary baseline. It exceeds the previous opt-in by 52 B RAM and 15,744 B application flash. Strict parity with that build is open. Check actual FFat cluster allocation before any migration. Do not format user storage. No production signing, remote publishing, flashing, power, peak heap, stack high-water or latency measurements were performed. P4 full linking remains outside this scope under the existing issue #155. Host P4 views give no assurance of a linked P4 firmware.

Reconcile any concurrent edits to the runtime, extension page, map viewport, menu, chat and locale tables. Keep the catalog reader, asset codec, receipt version, SDK, packaging scripts and page bindings together. Re-run the version and corruption matrix when changing the wire layout or storage implementation. Treat the release mechanism and board acceptance as independent deployment gates.
