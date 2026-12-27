# Offline theme integration review

The [handoff](../../themes/HANDOFF.md) starts at `d03cb1cf` and brings in
`e8cb6d3f`. The scope is the opt-in ESP theme runtime. Linux keeps its
existing presentation and APRS radio entry. Theme authors control presentation
within the [layout contract](../../themes/layouts/README.md). Firmware still
owns device access, data persistence, actions and confirmation.

## Behavior checked during integration

| User expectation | Evidence and limits |
| --- | --- |
| Default retains the original appearance | [Native LVGL render comparison](../../tests/theme/check_renderer.py) compared the original, factory and Term versions of seven page states on T-Deck and Pager. The default pixels matched the original. Term rendered differently. The [gallery](../../themes/index.html) contains additional reference examples, not a fresh hardware capture of every route. |
| The same card works across profiles | [Shared card](../../tests/theme_integration/shared_card.py) booted nine target binaries, then added one independent T-Deck release without recompiling. Only T-Deck saw two candidates. The other eight saw one. Browsing left the choices unchanged. Watch S3 media is simulated. The physical watch has no removable theme entry. |
| Choosing a release is explicit | [Runtime cases](../../tests/theme_integration/check.py) exercised List/Grid, two versions of one theme ID, active and next version labels, restart, rollback, uninstall and restoring Default after installed receipts disappear. The [action harness](../../tests/extension_actions/theme_ui.cpp) checks color and paper controls. |
| Operation survives storage faults | A simulated busy SD read after partial layout decoding falls back to factory without rewriting either selection slot. A later boot restores the selected theme. Tests also covered stale media, failed flushes, invalid releases, loss of the card and factory recovery. [Store tests](../../tests/theme_store/check.py) ran under ASan and UBSan. No physical power cut or hot removal was performed. |
| The SDK is usable independently | Generated and verified the [SDK](../../tests/theme_sdk/README.md), checked 86 route IDs across nine profiles, loaded all 40 factory and 40 Term image sources, and exercised installation of a third-party package with an isolated test key. The ordinary extension catalog rejects theme packages. |
| Existing controls and data still work | Tested menus including repeated M, text input, focus restoration, navigation teardown, settings, map life cycle, group persistence, and contacts. The Linux simulator passed 162 tests. Eleven isolated Cardputer Zero runs included APRS history under two local SSIDs, pagination, notification preemption, keyboard modals and softkeys. Live user settings were not used as test fixtures. |

## Resource comparison

Two ordinary baseline builds from `d03cb1cf` and two corresponding opt-in
builds with an ephemeral test key completed under PlatformIO. The measured
candidate tree was `83fc3ac55ec446ef09e5aee7a764d175abac98b3`. Subsequent
edits were limited to tests and this review. All four partition tables matched.
Both paired images contained the expected public key, contract and factory
digest. The values below are bytes, with negative deltas indicating savings.

| Target | Static data RAM before / after | App before / after | OTA bytes free after | Net internal change, 4 KiB clusters | Projected change, 16 KiB clusters |
| --- | ---: | ---: | ---: | ---: | ---: |
| T-Deck | 98,040 / 97,824 | 5,098,208 / 4,749,456 | 1,542,000 | -242,256 | -119,376 |
| T-Deck Pro A7682E | 102,660 / 101,508 | 3,966,544 / 3,831,936 | 2,459,520 | -28,112 | +94,768 |

Net internal change counts one application and the allocated factory files.
The [FFat round trip](../../tests/theme_assets/measure_ffat.py) measured 26
clusters of 4,096 bytes for each of nine profiles. On a legacy 16 KiB volume
the same files could occupy 229,376 bytes. **Do not assume the Pro migration
fits an existing volume or format it to make room.** These results do not
establish runtime resource parity.

## Release limits

No production signing, device flashing, user volume formatting or distribution
was performed. Retest peak heap, stack, power, media latency and OTA on each
physical board before release. The P4 link and AMOLED build limitations from
the handoff remain open. The separate phase 7 architecture check still expects
`hostlink::bridge::on_team_state_changed()` in the ESP event dispatcher. The
same check failed on the base commit. This integration leaves that dispatcher
and the check for this call unchanged.
