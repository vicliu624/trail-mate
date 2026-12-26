# Phone runtime retirement evidence

The old Meshtastic and MeshCore phone BLE servers are retired. Linux APRS
connects to external radios through a separate BlueZ central. This change does
not enable APRS or Bluetooth central/scanning roles on ESP32.

The shared phone engines, sessions, runtime interfaces, dead forwarding headers
and obsolete simulator smoke target have been removed. Linux common and
ESP-IDF source lists no longer compile those engines.

The `core_phone` include dependency retains configuration defaults and
normalization for Linux/embedded `.tms` stores and USB/HostLink. Persisted
records are unchanged. The two corresponding `chat/ble` configuration
forwarding headers remain for live callers.

The Phase 4.5 gate now requires the configuration headers, rejects additional
source files in `core_phone`, rejects retired runtime references in
application/platform/module sources, and rejects phone-server manifest bindings.
Existing mesh and GPS gates remain enabled.

## Impact review

GitNexus upstream analysis found one HIGH risk symbol in the removed engine:
`logDual`, with 20 direct callers and two processes (`handleToRadio` and
`handleAdmin`). All callers and both processes belong to the retired
implementation. This risk was reported before removal. Configuration headers
were excluded from deletion. Architecture-gate changes each had one direct
caller and LOW risk; four dead forwarding headers had no graph callers.

## Verification on 2026-12-02

- `python -X utf8 tools/architecture/check_phase45_ready.py`: PASS.
- `python -X utf8 scripts/check_esp_stack_hygiene.py`: PASS.
- Windows Debug CTest: `ble_preferences_read`, `ble_preferences_storage`,
  `tms_c6_extension`, and `tms_settings_records`: 4/4 PASS.
- ARM64 radio probe and Cardputer Zero Wayland/fbdev builds: exit 0.
- `llvm-ar t` on the rebuilt Linux common archive contains no phone core or
  phone session object entries.
- `pio run -e tlora_pager_sx1262 -j 2`: SUCCESS, 81.235 seconds. The release
  USB CDC management-present/DFU-absent check passes. No Linux APRS library or
  retired phone engine compile entries occur in the build log.

Rebuilt Linux executables match installed dev9:

| Artifact | SHA-256 |
| --- | --- |
| Cardputer Zero Wayland | `0716066de130d111a031c803c77288fea79cc8c0880a2ee685dddc94786e5895` |
| Cardputer Zero fbdev | `66b8c543a4c851255786a831b1b523390e90db494228d4dbdbb8e8b83a70f533` |
| ESP32 Pager ELF | `b47b125802760202a36a187f09c4cdf6fe0dc57063402917f2412dea3c3b5a47` |
| ESP32 Pager binary | `c31c508c8f5f3f1f77bd34ca0e784d8bcf2e307f2707290a5e3e8632e8d08d39` |

No new Linux deployment is needed for this removal because final executables
are unchanged. The ESP32 artifact was built for verification and not uploaded.
These checks do not qualify physical USB transport, native radio connection
stability, or remaining hardware acceptance gates.
