# Linux radio/APRS acceptance matrix

Cardputer Zero is running the local 1.3.0-rc.2 candidate based on 98111f0f.
The [RC2 message evidence](aprs-rc2-message-evidence.json) covers the installed
FBDev application at approximately 50 cm with Wi-Fi connected. Earlier RC1 and
development build records are historical. No stable release is implied.

| Requirement | Current evidence | Remaining acceptance |
| --- | --- | --- |
| Linux-only composition; no ESP32 APRS UI/backend or BLE-role enablement | Linux CMake/UI guards; 12 module/platform selector cases; all 16 PlatformIO environments exclude Linux APRS libraries; complete ESP32 Pager build passes without those libraries | Final affected-source/platform-boundary review before release |
| Unified packet interface and UV-K10 Pro first adapter | C++17 contracts, compiled registry, portable K8 adapter tests | Real Linux controller interoperability |
| Extensions adapter entry separate from resource packages | Production Extensions source and radio-control port; live connection/diagnostic snapshot checks installed in dev14 | Remaining catalog, scan completion, peer selection and error interaction coverage |
| APRS operates alongside mesh protocols | Independent service/settings/typed identities; no APRS MeshProtocol value | Concurrent real mesh/APRS operation and remaining mesh-mode UI regressions |
| Connection, firmware handshake, forwarding enable, 0x02E1 receive, bounded raw logs | Private GIO tests on ARM64; stock-radio RF-to-BLE via Windows; one native Pi handshake/forwarding/RF-to-0x02E1 success under a temporary diagnostic profile, with exact AX.25 and K8 CRC verification | Repeatable production-profile connection and sustained real RX; diagnostic success alone is insufficient |
| Bluetooth-to-RF transmission | Installed Zero application sent zero ui 5 to BI8TCX-13. PlutoSDR recovered the matching frame and valid FCS at 430.025 MHz | Sustained traffic and longer range |
| Distinct APRS Messages, Contacts cards, Map and Node info | Production native screenshots, typed conversation projection, keyboard map-to-Node-info case | Remaining mesh protocols and physical interaction |
| Map has symbols without persistent callsign labels | Inspected 320x170 renders; real LVGL identity/focus/reorder/retirement tests | Moving multi-station reception on hardware |
| Callsign/SSID and full APRS settings | Catalog/editor and live display settings; native checkbox-navigation red/green proof and 18 editor/display/symbol regressions; fix installed in dev13 | Remaining field instances, decimal/path editors and physical interaction coverage |
| Symbol presets retain existing style | Back/Menu renders; menu keyboard routing; primary and alternate A# Save & use commits and separate-process reload; overlay cancel preserves revision; inspected native overlay edit image | Physical keyboard acceptance and remaining symbol-menu edge cases |
| Messages/ACK/retries and durable restart handling | Desktop-launched application received ZERO RX 143006, sent message 00002 and displayed APRS ACK received after an RF ack00002 from the SDR test peer. Two R0006 notifications yielded one stored message | Independent field peer and endurance testing |
| Qualified local position and beacon scheduling | Age/stale/motion tests; remote APRS position excluded as own GNSS; timed/SmartBeacon/link-state cases | Real local GNSS to RF and status-rotation acceptance |
| Resource suspension distinct from screen blanking | Multi-source runtime API; native logind delay-inhibitor hook and ARM64 GIO/FD cases; private BlueZ stop/resume and pending-TX regressions; native call hook; maintenance guards and HostLink import regressions | Physical interruption/timing and supported-host OS sleep; Cardputer Zero reports CanSuspend=na |
| Factory reset includes APRS settings | Transactional reset token; file reset before service load; Windows/ARM64 failure/retry/idempotence checks and two real exec restarts with later edit preserved | Physical power-cut testing and final UI acceptance |
| Notifications and filtering | Seven-category native LVGL map/queue matrices, full destination and exact-SSID ignore cases; Windows/ARM64 actual AX.25 decoder/service/file-store notification chain; duplicate, native notice and expiry/focus/teardown cases | Remaining wire-category combinations and physical sound/wake; see [received-data validation](aprs-received-presentation-validation.md) |
| Transient recovery, manual disconnect, daemon owner loss | Private GIO retry, delayed connect, owner loss and NotConnected cases | Real daemon/controller restart and native radio reconnect |
| Legacy phone BLE | RC2 keeps the current mainline ESP, nRF52 and shared phone sources. Linux phone server retirement is separate from the new radio central | Review remaining platform documentation and build boundaries |
| Preserve USB/HostLink | Two production-linked configuration regressions executed on ARM64 with OpenSSL | Physical transport-level USB/HostLink regression |
| Installed normal application | APPLaunch menu handoff, installed FBDev executable hash, injected keyboard events and framebuffer captures verified. K10 selected from Extensions through Menu and Radio adapters | Physical key and panel inspection |

## Resource lifecycle qualification

`LinuxAprsRuntime` now has independent maintenance, realtime and system-sleep
holds. Native call reservation and maintenance/import/reset owners are wired;
private GIO tests exercise quiescence, resume, multiple owners and held-TX
outcomes. [Late-receipt regressions](aprs-late-receipt-evidence.json) now qualify
old local GATT/radio replies after resume and matching remote APRS ACK/rejection
after uncertainty and restart. The [native logind owner](linux-aprs-system-sleep.md)
now passes private FD/event and hold-ownership integration checks; physical timing
and actual system sleep still require qualification. Display blanking alone must not disable background
reception. Dev9 contains the resource-owner and LE-discovery wiring, late-ACK
handling and [durable handoff intent](aprs-outbound-intent-evidence.json).

## Hardware gate

RC2 establishes the native message path with temporary coexistence mode 1 and
a five-second supervision timeout. A subsequent device-local event watcher
applied the same settings for the numbered replay test. That helper is not
bundled in the Debian application package. Default settings and one-metre
operation still have establishment and timeout failures. The first connection
can fail even with the profile active. No range or first-attempt guarantee
follows from the successful message exchange.

### Historical diagnostic trials

Qualified SDR captures now identify the Pi and successful Windows connection
requests, plus the Pi's initial repeated LL_VERSION_IND packets. Runtime
coexistence mode 1 permits native Pi ATT with WLAN associated; reverting mode
zero reproduces failure with the same channel map. Deferring the remote-feature
request also separates a procedure-ordering failure from lack of feature support.
A verified 7.5 ms per-peer request lets BlueZ complete feature reading and reach
GATT. Later guarded native trials complete subscription and submit the
handshake, but receive no accepted firmware response. Paired WLAN-on/off
captures show timely CRC-valid radio ACKs that the central fails to accept.
Controlled stock-controller DTM tests independently reproduce a strong
negative-frequency-offset sensitivity; the [DTM receipts](uvk10pro-ble-dtm-evidence.json)
retain the finite test-transmission and restoration evidence. MTU-23 trial 9
failed during BlueZ adapter initialization, before a valid radio test. The
[air investigation](uvk10pro-ble-air-investigation.md) records these controls.
No stable Linux APRS handshake/RX or persistent platform fix is accepted yet.
Guarded trial 10 subsequently completes the native handshake and forwarding
request and receives an exact matching RF test packet; see
[native RX evidence](uvk10pro-native-rx-evidence.json). This one-shot result uses
a temporary daemon/kernel/connection profile. Trial 12 with the stock daemon
fails before GATT and cannot establish a daemon-level difference. Stable
production-profile interoperability remains open.
Independent RF measurements continue to prove stock-radio protocol capability
without substituting for Linux interoperability.

See [implementation status](aprs-implementation-status.md),
[native UI evidence](linux-aprs-production-ui-validation.md),
[deployment](linux-aprs-device-deployment.md) and
[hardware evidence](uvk10pro-hardware-validation.md) for detailed scope and limits.
