# Linux radio/APRS implementation status

## Current integration

The 1.3.0-rc.2 development line includes APRS in the shared communication
workflows. See [the build and ownership matrix](../specification/COMMUNICATION_ENTRY_POINTS.md)
and [the notification and persistence contract](../specification/TEAM_AND_NOTIFICATION_ENTRIES.md).
A theme can change the controls used to open, review or cancel a draft.
It cannot change the stored local SSID, select a different recipient or
authorize transmission. Run the SSID history and contact scenarios with
both the native and signed layouts.

Hardware acceptance, publishing and installing a build are separate steps.
The historical results below apply to the revisions named in each entry.

## Earlier release candidate

The earlier installed candidate was `1.3.0-rc.1` (`1.3.0~rc.1` for Debian).
It included the Chinese resources available at the time. Normal installed-launcher startup, version/hash and package
verification pass; see [deployment evidence](linux-aprs-1.3.0-rc.1-deployment-evidence.json).
The stable target is 1.3.0, following the published stable baseline 1.2.3. Remaining
closeout work focuses on installed-resource interaction and real production-profile
Bluetooth/RF acceptance, not additional resource optimization.

The [acceptance matrix](aprs-acceptance-matrix.md) maps the full approved scope
to current evidence and remaining gates. The runtime now exposes a suspension
entrypoint; host resource-owner wiring and live connection quiescence/resume
remain separate gates from core fake-radio Suspended tests.

## Implemented and exercised so far

- Installed dev9: valid remote APRS ACK/rejection can resolve durable
  OutcomeUnknown history after restart, with exact peer/local identities and
  message-number matching. Queued-but-unsubmitted messages cannot be
  acknowledged. Windows and target ARM64 regressions pass; storage failure
  preserves visible/durable uncertainty. A private GIO resume case delivers old
  WriteValue and 0x02DE replies and verifies that they do not imply remote
  confirmation. See [late-receipt evidence](aprs-late-receipt-evidence.json).
  Dev9 also persists Sending intent before transport admission and preserves
  uncertainty if post-rejection rollback cannot be saved. Busy/NoCapacity
  retries are bounded without consuming actual transmission attempts. A valid
  remote ACK remains eligible after local acceptance-state persistence failure.
  See [outbound-intent evidence](aprs-outbound-intent-evidence.json).

- The Linux BLE central establishes caller-scoped LE-only discovery during
  initialization and retries cleanly after filter setup failure. A real stock
  controller scan under user pi records no classic Inquiry. Private-bus
  initialization, RX, reconnect, owner-loss and suspension cases pass, as do
  both ARM64 application links. See [discovery evidence](linux-aprs-le-discovery-evidence.json).
  This is installed in dev8; normal-entry startup and retained-resource auditing
  pass. It does not prove a stable radio link.

- C++17 packet/adapter contracts; explicit typed APRS station and group addresses.
- UV-K10 Pro K8 framing/CRC, GATT discovery/subscription state machine, accepted
  UTC handshake, known firmware profile, forwarding request, 0x02E1 normalization,
  retained RX pool, session isolation and bounded TX receipt tracking.
- Explicitly user-enabled 0x02DD submission/FCS and 0x02DE radio acceptance.
  No command result is presented as remote APRS delivery.
- A real PlutoSDR RF burst was received by stock K10 Pro firmware 8.01.49 and
  returned as a CRC-valid `0x02E1` FFF3 notification over the Windows diagnostic
  control. Its 42 AX.25 bytes matched the generated transmit frame exactly;
  the capture now passes adapter replay regression. Direct Linux connection
  acceptance is still open; this does not enable a Windows product backend.
- The exact normalized RF capture also passes APRS-core replay: it creates the
  typed BI8TCX-15 contact with Radio/BLE provenance and no invented position,
  chat message, or transmission.
- Vendored user-supplied aprs-weave pure protocol and artwork subset under
  `third_party/aprs_weave`, with source hashes; no sibling build dependency.
- APRS receive parsing, direct/group message records, duplicate checks,
  durable-before-ACK policy, separate radio/APRS receipt states, message retries,
  and manual/timed position beacon groundwork.
- Versioned explicit settings/message encoding, checksums, single-writer lock,
  atomic replacement, Linux fsync paths, revision conflict handling and restart
  message-ID preservation. No raw structure dumps.
- Linux worker facade with bounded UI commands and caller-owned read models;
  raw notification capture to a bounded per-run JSONL file.
- Raw capture shutdown drains admitted backlog; file-open/write failures and
  quota losses are accounted in the radio snapshot. Real file-stream tests,
  including Linux `/dev/full` and maximum-size chunks, passed on Cardputer Zero.
  See [notification capture](linux-aprs-notification-capture.md).
- Restart recovery durably pauses queued outgoing messages and marks interrupted
  sends/ACK waits as outcome unknown, without automatic replay. Recovery-write
  failures, idempotent restart and absence of unintended TX are tested.
- Runtime event coalescing and admission backpressure preserve individual
  settings completions while UI polling is suspended; admission resumes after
  draining the event ring. The pressure scenario is covered by a runtime test.
- BlueZ central implementation using GIO: explicit peer selection, discovery,
  notifications, MTU-aware writes and asynchronous completion events. It never
  exports phone GATT services. The GIO branch builds and executes on the target,
  and guarded native Pi trial 10 completes handshake/forwarding and receives
  one real RF packet with exact AX.25 and K8 CRC verification. It uses temporary
  daemon/kernel/connection settings; repeatable production-profile acceptance
  remains open. See [native RX evidence](uvk10pro-native-rx-evidence.json) and
  [hardware validation](uvk10pro-hardware-validation.md).
- Linux application startup/shutdown and shared UI binding. Settings has an
  optional APRS category; Extensions has an optional Radio adapters entry.
- Production LVGL settings/editor/symbol/device-selection pages are written and
  independently compiled. They still need runtime interaction/render testing.
- Typed APRS hooks are written for Messages, Contacts cards, Map and Node info.
  Live local GNSS sampling and SmartBeacon groundwork are wired. These paths
  still require complete production application and interaction verification.
- Private native fixtures verify APRS contact cards and 24-pixel person artwork,
  message source/unread display, conversation entry, Node info and persistent
  read-state updates while Reticulum is selected. Initial-render overlay and
  APRS keyboard routing/focused-row issues found by these runs were fixed.
- The settings editor now presents validation errors inside its modal while
  retaining input. Native keyboard replay verifies SSID rejection, callsign
  save feedback/focus and cancel restoring the unchanged SSID/focus. Map marker
  slots remain stable during an active press; map interaction coverage is pending.

## Remaining before feature completion

- Verify typed APRS conversations in existing Messages and APRS stations in
  Contacts cards, Map and Node info; verify mesh identities remain intact.
- Verify live GNSS age/motion, SmartBeacon scheduling/status rotation and
  restart/suspend behavior beyond message recovery.
- Complete notification/display/filter behavior, plugin catalog presentation,
  bounded raw capture error accounting and reconnect/error recovery review.
- Review and remove obsolete phone BLE implementations and UI/config hooks,
  retaining USB/HostLink and shared protocol consumers.
- Exercise native LVGL navigation, text/choice editing, Save/Cancel, focus
  restoration, symbols and layering using actual production page code.
- Complete physical APPLaunch/keyboard/LCD and remaining UI acceptance. Full
  ARM64 application build, engineering-package installation, installed-launcher
  smoke and isolated BlueZ integration tests have passed; these do not qualify
  physical interaction or the native controller-to-radio connection.
- Run full affected application regressions, platform-boundary and ESP stack
  checks, formatting and GitNexus change detection before any commit.
- Complete native Cardputer Zero Bluetooth interoperability. Stock K10 RF-to-BLE
  and Bluetooth-to-RF have independent hardware evidence using the Windows
  diagnostic central and PlutoSDR. The Pi still fails before GATT with HCI 0x3e.

## Current verification evidence

`LinuxAprsRuntime::setSuspended` now supports independent Maintenance, Realtime
and SystemSleep holds without rewriting persisted settings. It closes admission
for scan/connect/message/manual beacon requests, stops discovery/session work,
suppresses reconnect while held and retains manual-disconnect intent. State is
Stopping until the transport is quiet, then Suspended. Screen blanking does not
request a hold. Native call resource ownership is now wired as described below;
maintenance is now guarded as described below; OS-sleep integration remains open.

Settings import, factory-reset preparation and identity replacement now acquire
an APRS Maintenance lease before their storage-changing phase. The guard waits
up to six seconds for a quiet session, releases its hold on an unsuccessful
operation and retains it for a committed/restart-pending operation. A store-open
fault before any radio session counts as quiet so repair is not blocked. Its
standalone runtime test covers timeout cleanup, coexistence with Realtime and
retention until shutdown. Full ARM64 build and ESP stack hygiene pass.

The existing HostLink snapshot and transfer regression programs were relinked
with the current Cardputer Zero common library and passed on the device using
private temporary state and SDL dummy audio. Logs are
`maintenance-hostlink-snapshot.log` and `maintenance-hostlink-transfer.log`.
This checks configuration import compatibility, not live-radio maintenance or
the factory-reset UI. The reset policy includes APRS, but the new file-backed
APRS settings are not yet cleared by the legacy SQLite-only reset transaction;
that gap is now addressed by the reset-token protocol below.

Factory reset now commits a unique 16-byte APRS reset token in its SQLite
transaction, in an internal namespace not owned by ordinary settings imports.
At APRS bootstrap, the locked file store commits default APRS settings and
disabled/unselected radio settings before recording the token as completed.
The runtime loads service/radio settings only after this succeeds; a partial
failure leaves it faulted rather than connecting with old radio configuration.
Reprocessing the same completed token preserves later user edits. Journal and
contact data are retained.

File-store tests pass on Windows and ARM64, including failures between settings
commits and before the receipt commit, retry, repeated-token idempotence and
preserved message IDs/contacts. The expanded existing Linux factory-reset test
also passes on the device: SQLite rollback preserves the old configuration,
the first real exec restart resets APRS, and a second exec preserves a later
SSID edit. Test state is private, LoRa is disabled and SDL uses dummy audio.
Logs are `reset-store-regression.log` and `reset-app-regression.log`. Full ARM64
application build, runtime tests, stack hygiene and diff checks pass. Physical
power-loss testing is not claimed. Installed dev7 predates these source changes.

The backend-unavailable runtime test covers pre-start holds, multiple sources,
Busy admission, queue pressure and unchanged settings revision. An additional
case reproduced a stale Suspended read model after resuming from backend
failure; the publisher now restores Unavailable/BackendUnavailable and the
regression passes. Full ARM64 application build passes. This source is newer
than installed dev7.

Active GIO session suspension now passes on ARM64 against the owned private
BlueZ fixture: `suspension-active-1` receives six frames and records fifteen
exact raw chunks across three fresh handshakes. Independent holds keep the
session stopped; release reconnects and receives new data. A manual Disconnect
while suspended remains effective after release until explicit Connect. The
probe checks Busy admission and quiet intervals; the runner checks the exact
three handshake/enable command pairs, notification evidence and no RF TX.
`suspension-baseline-1` and `suspension-failure-recovery-1` also pass (two/four
frames and five/ten chunks); the latter combines failed first connection,
service-owner recovery and NotConnected cleanup. This is private-bus GIO
integration, not physical BLE.

The Linux application now binds native call-resource ownership to the Realtime
suspension source. Call reservation/release publishes serialized notifications
outside the audio mutex, including worker cleanup. The callback captures a weak
runtime reference; APRS may shut down before the audio owner without leaving a
raw callback pointer. LinuxAppServices holds the runtime through shared ownership
and creates this call binding after the APRS instance. The non-APRS composition
keeps its original default audio binding.

On-device ARM64 regressions linked to the current Cardputer Zero common library
pass for native call service, session and routes with SDL's dummy audio driver.
The service test asserts callback acquisition/release, actual APRS Suspended
state, Busy connection admission and restoration after call release, alongside
its existing codec/mute/failure/timeout/active-shutdown cases. These tests use
fake PCM/private APRS state and do not qualify physical audio or real BLE. The
full ARM64 application build passes. The temporary CMake test injection was
cleared after building the regression executables. Installed dev7 predates this
source change. The LinuxAppServices class impact was HIGH (16 direct references,
53 affected symbols including GTK settings); GTK composition remains unverified.

`suspension-pending-tx-1` also passes on ARM64. The private peer receives a TX
write but holds its D-Bus reply; the probe waits for a dedicated diagnostic
notification in the raw log before requesting suspension. The outgoing message
becomes OutcomeUnknown and retains that state after reconnect. The runner
requires exactly one simulated TX request, two handshake/enable pairs, four RX
frames and eleven exact raw chunks, with no automatic TX replay. Permission is
enabled only inside this guarded private-bus probe and disabled before reconnect
to prevent fixture-generated ACK traffic. No physical controller or RF is used.
Late reply/ACK ordering and physical interruption remain separate gates.

The production APRS pages implementation has been formatted with clang-format
14.0.6 after upstream checks on its 31 indexed symbols (29 LOW, two MEDIUM for
the page-open and deferred-dispatch helpers). Its format check and full ARM64
application build pass. This is a readability-only source change after dev7;
it does not add hardware interoperability evidence.

The unused shared phone pairing popup and phone BLE UUID/runtime/snapshot bridge
headers have now been removed, along with the popup's Linux source registration
and obsolete PlatformIO exclusion. All 38 indexed class/method/function targets
were checked upstream: 37 LOW and one MEDIUM (`IPhoneBleRuntime`, six direct
references in already removed ESP/nRF52 files). Current source/include search
finds no references in modules/platform/apps/CMake. The complete ARM64 app
relinks after popup removal and remains up to date after removing unused
headers; ESP stack hygiene passes. Shared phone codecs and USB/HostLink consumers
are retained. This source cleanup is newer than installed dev7; no MCU firmware
was built or uploaded for these already-unused files.

Stock K10 Pro Bluetooth-to-RF transmission is now independently verified: one
BI8TCX status frame sent through the measured 0x02DD layout was accepted by the
radio and recovered from PlutoSDR IQ with valid FCS and exact 49-byte equality.
The production adapter's output matches the captured request in a new passing
regression. This complements the earlier RF-to-BLE proof; native Pi controller
interoperability remains unverified/failing. See
[hardware validation](uvk10pro-hardware-validation.md) for evidence and limits.

The BlueZ callback's failed-Disconnect branch now releases its local device
path. Previously a failed initial Connect followed by NotConnected cleanup
retained that path and rejected later connections as Busy. A private GIO test
reproduced zero frames/Busy before the fix, then passed one successful retry and
receiving afterward. A combined first-failure plus service-owner-loss case also
passed with four frames, ten exact raw chunks and one message notice. Installed
dev6 includes this fix. This corrects local retry state; it does not fix the
real HCI `0x3e` failure.

An additional manual-Disconnect/NotConnected case passed without a further
production change: the adapter ignores Failed events while stopping and then
handles Disconnected as Disabled/error 0. A three-way combined test (initial
Connect failure, service-owner restart, final NotConnected disconnect) passed
with four RX frames, ten exact raw chunks and one message notification. These
private-bus cases do not qualify the real Bluetooth controller.

A later map keyboard regression found and fixed focus loss during the APRS
layer's periodic hide/show cycle. Current marker slots now remain visible;
only unused slots are hidden. The production private-GIO keyboard-event test
keeps focus across 600 ms and opens the correct APRS Node info with Tab/Enter,
verified by assertions and native screenshot. This fix is installed in dev5.

The engineering build is now installed on Cardputer Zero as
`trailmate 1.2.4+aprs.20261201.7`, with a complete user-state backup and retained
TMAP resources. Installed launcher execution reached UI ready and exited 0;
the running executable and installed hashes match the manifest. Physical
APPLaunch handoff and full hardware acceptance remain open. See
[device deployment](linux-aprs-device-deployment.md) for artifact provenance,
backup, hashes and exact scope.

The full Cardputer Zero composition has built and linked successfully for
GNU/Linux ARM64 using Clang 19 and the device's development libraries. Wayland,
fbdev and screenshot-capture executables are included. The engineering DEB
package was generated successfully. The separate single-job native GCC build
also completed with exit 0 after source-staging repair and restart recovery;
its incremental dry run was clean and its native capture executable rendered
the APRS overview successfully.

The capture executable runs on the device with private settings, SD and cache
directories. Settings, its category menu, the APRS overview and General page
were rendered using production LVGL code. The SSID rejection modal and callsign
save path have been exercised. This is limited native UI evidence, not normal
launcher installation, physical LCD/keyboard acceptance, or complete interaction
coverage. See [production UI validation](linux-aprs-production-ui-validation.md).

Native Windows/MSVC CTest suites, each with assertions enabled:

```text
tests/radio_uvk10pro       k10_protocol
tests/core_aprs           aprs_service
tests/aprs_file_store     aprs_file_store
tests/linux_aprs_runtime  linux_aprs_runtime (backend-unavailable build)
```

All four passed during the current development session. Standalone production
LVGL page compilation passed under `tests/ui_aprs_compile`.

Compile-only Linux verification used Clang targeting x86_64 Linux and verified
Debian Bookworm development packages extracted into an ignored sysroot. The
GIO-enabled central backend, POSIX store, worker, binding, K10 adapter, APRS core,
settings editor and LVGL pages passed syntax checks. The modified production
Settings, Extensions and LinuxAppServices translation units also passed with
the Linux feature enabled. This is not linking, Linux execution or RF evidence.

## Private BlueZ integration evidence

## Private BlueZ boundary regression

The production GIO-enabled Linux probe passed the private-bus integration test
on Cardputer Zero. The runner verified that the private `org.bluez` owner was
its own child process before launching the probe. The test exercised discovery,
connection, notification subscription, the 8.01.49 handshake, forwarding enable,
two incoming frames, typed message projection, exact recording of five raw
notification chunks, and disconnect. No RF transmit command was issued.

The peer deliberately delivers a handshake notification before acknowledging
the write. The forwarding command must still wait for write completion. A
second case delays the Connect reply by 6.5 seconds: the original five-second
D-Bus timeout failed, while a twelve-second Connect timeout passed. Other
D-Bus operations retain their five-second timeout. The ordinary case passed
again after the change. Target evidence is under
`bluez-private-tests/private-gio-2` and
`bluez-private-tests/private-gio-slow-after` in the integration work directory.

These tests qualify the D-Bus boundary and application processing, not the real
Bluetooth controller. The direct Pi-to-radio link remains blocked before GATT
with HCI status `0x3e`, including the user-confirmed cold-restart comparison.

## Platform constraints

### Beacon position qualification

New deterministic core regression cases exercise timed beacons at the supported
30-second minimum interval. Explicitly stale GNSS fixes now block transmission
even if their timestamps are recent. A coordinate-only local update clears
previous speed/course/altitude evidence rather than attaching it to a new fix.
Both regressions failed before their respective fixes and passed afterward.

The tests also verify age expiry at the next due interval, rejection of remote
APRS positions as local GNSS, APRS enable/TX permission gates, automatic-off
behavior, and manual request behavior with automatic scheduling off. The motion
test checks encoded AX.25 payloads through a fake radio. It does not emit RF.
Core and Linux runtime tests, full ARM64 build and stack hygiene pass.
Additional core tests now cover SmartBeacon fast-speed timing, heading wrap
across north, minimum turn gap/speed, one outstanding submission, link fault
and suspended phases, and one current beacon after reconnect without a catch-up
burst. A separate manual-mode case verifies expiration of an offline request
and acceptance of a fresh request afterward. These run the production core
against a fake radio; actual BlueZ reconnection, OS suspend and RF behavior
remain separate acceptance gates. No production change was required by these
additional tests did not require production-code changes.

These fixes first shipped in dev4 and remain in dev5; installed executable hashes
and a successful launcher smoke are recorded in the deployment document.

### Legacy phone-server removal

LinuxAppServices no longer owns, constructs, configures or ticks the obsolete
LinuxPhoneRuntime. Its source/header and common-build entry were removed, along
with the phone GATT options, presenter callback and facade forwarding method.
The legacy phone BLE setting remains false for persistence/interface
compatibility; this setting does not control the APRS radio central.
The obsolete runtime test registration was removed. The full Cardputer Zero
ARM64 application builds without this runtime in its generated build graph.

The subsequent caller audit removed the unreferenced Linux phone facade,
protocol-session wrapper and Bluetooth-config wrapper, including their headers,
three obsolete test sources and build registrations. All 170 indexed callable
and class symbols in that slice received upstream impact checks: 167 LOW and
three MEDIUM, with no HIGH/CRITICAL. Remaining references were internal to the
removed layer or its tests. The Cardputer Zero application rebuild/link passes.
The Linux source cleanup is included in installed dev5.

The low-level Linux phone GATT server, pairing agent, legacy bus/adapter
selection library, phone pairing UI binding and GATT/dispatch queue helpers
have also been removed with their obsolete tests and build targets. Upstream
checks covered 108 symbols in the low-level slice (107 LOW, one MEDIUM) plus
five LOW dispatch-queue symbols. The K10 central uses an independent GIO path.
The complete Cardputer Zero application links without the old library, and the
production probe's private GIO regression still receives two frames and records
five exact notification chunks with no RF transmit command.

The ESP Arduino phone-service implementations and their private headers have
also been deleted: twelve files already excluded unconditionally by the
PlatformIO library's `-<ble/>` filter. The disabled BleManager implementation
and IDF stub remain for the existing application contract. All 451 indexed
callable/class symbols received upstream impact checks (445 LOW, six MEDIUM,
no HIGH/CRITICAL). No USB/HostLink implementation or shared core_phone codec was
removed, and no ESP APRS feature was enabled. Source-reference search and the
ESP stack guard pass. No new ESP firmware build/upload was performed for this
excluded-source deletion.

The architecture report is non-blocking and still lists 1036 repository-wide
findings; exit 0 is not a clean architecture result. Filtering its actual
relative paths to the four new APRS modules found no matches to those rules.
This limited check does not qualify the entire repository or every Linux file.

The nRF52 phone GATT implementations have now also been removed (13 private
service/facade/bridge files). BleManager is a no-state compatibility object;
it never starts services and reports disabled/no pairing. The node facade's
public BLE enable methods likewise remain disabled. This preserves the existing
default `TRAILMATE_NRF52_BLE_DISABLED=1` behavior; earlier notes describing these
compiled sources as active runtime services were too broad.

Upstream analysis covered 360 service/implementation symbols plus the manager
header and two public facade methods. One local logging helper was CRITICAL
(35 callers in its own deleted file, old service start/update flows); this was
reported and inspected before deletion. The valid `gat562_mesh_evb_pro`
PlatformIO target built successfully with exit 0. No firmware was uploaded.
The attempted historical `t-echo-lite` name returned UnknownEnvNamesError;
there is no current configured environment by that name, so it is not qualified.

Remaining cleanup concerns compatibility interfaces/widgets and shared
wire/config consumers, not an existing phone GATT implementation in these
platform folders. The Linux cleanup is installed in dev5; MCU cleanup is source
only, with no MCU firmware upload. This does
not qualify USB runtime behavior or other Linux UI targets; full application
rebuild/link evidence currently covers Cardputer Zero.

Two existing HostLink regression programs were linked against the cleaned
Cardputer Zero production common library and executed on the device with
assertions enabled and OpenSSL support active. The configuration-snapshot case
passed frontend flush, immutable TMSET7 pagination, hashes, ownership,
cancellation, errors and capability advertisement. The configuration-transfer
case passed durable resume, duplicate chunks, validation, queued abort, atomic
base conflict, receipt rollback, restart and fresh-process commit replay.
Both use their own PID-specific temporary state and disable LoRa. Device logs
are `hostlink-snapshot-regression.log` and `hostlink-transfer-regression.log` in
the integration work directory. All test processes exited. This verifies the
management/configuration implementation, not physical USB serial transport.

### Station report notifications

The APRS core now emits typed `ReportReceived` observations independently of
messages. Mic-E, position, weather, object, item, status and other categories
use the seven-bit popup/sound masks. Complete unsupported report payloads use
Other; malformed or encapsulation-invalid reports do not produce notices.
The runtime applies the exact callsign/SSID ignore policy and forwards eligible
reports to the same incoming notification presenter as chat. A report shows
its localized category and leaves the message journal and read state unchanged.
The private GIO report test exercises this path with RF transmission disabled.

### Message notification details

Linux MT, MC and Reticulum text goes through the message ledger and SQLite.
Only a newly inserted incoming record triggers the chat observer. Replaying a
stored message can complete the transport receipt without generating a second
observer event, unread increment or automatic response. A transient write
failure keeps the existing bounded retry path.

APRS preserves both station identities, the original APRS message number and
the read bit in its own journal. A successful new append invokes a synchronous
observer. Hydrating the journal or publishing a snapshot cannot trigger the
observer. A numbered duplicate in the retained history can be acknowledged
again without repeating the alert. An append failure skips both the alert
and the ACK. Unnumbered messages do not have a guaranteed replay identity.

Private messages, groups and bulletins keep independent popup and sound
settings. The APRS queue holds 32 notices, drops new ones when full and
records the drop count. The application consumes at most four per update.
The shared Message Alerts preference gates incoming chat alerts, including
wake and sound. Report masks remain independent.

A Linux shell with an in-app presenter uses the common Feedback queue and
SystemNotification. Other Linux clients retain optional freedesktop delivery.
The compact shell shows the sender and a raw, width-limited preview. A new
arrival replaces the preview and shows an additional count. APRS duration
zero stays visible until dismissal or replacement. A notification owns no
focus group. Dismissal never marks a message read. Earlier modal screenshots
describe a superseded UI.

The policy test passed with assertions enabled. The private GIO
`notifications-owner-recovery-1` test received four frames across service-owner
loss/recovery, recorded ten exact chunks, and required exactly one message
notice with zero drops despite duplicate replay. This test does not invoke the
desktop notification server or audio hardware.

### BlueZ service ownership recovery

The production central observes ObjectManager name-owner changes. Loss or
replacement invalidates pending operations by generation, cancels their calls,
clears device/notification endpoints and partial writes, ends interrupted scans,
and emits session disconnect. Reinitialization drains canceled callbacks before
releasing the old backend objects. The runtime rechecks initialization for each
connection attempt and clears a superseded scan error on successful recovery.

The private-bus test `owner-recovery-2` passed on Cardputer Zero: ownership was
released and restored, the runtime automatically repeated handshake/forwarding,
received four total frames, recorded ten exact raw notification chunks and
ended without an error. No RF TX was issued. The fixture retains its process and
connection while changing ownership, so a real daemon process restart, system
bus restart and physical controller recovery remain separate acceptance gates.
The subsequent `owner-recovery-3` case also passed the three-second quiet
interval after manual disconnect with automatic reconnect enabled.

### Linux reconnect behavior

Initial backend failure is also retryable on the same central instance. An
unsuccessful initialization releases its ObjectManager, connection, cancellable
and private GMainContext before the next attempt. A private-bus ARM64 test on
Cardputer Zero starts with Powered=false, changes it to true after three
seconds, and confirms initial failure followed by successful initialization.
The PID-guarded receipt is in `bluez-private-tests/initialization-recovery-1`.
This does not yet cover an established session's BlueZ daemon restart.

The worker now schedules reconnect attempts after a transient disconnect or
backend-unavailable result when the selected peer and reconnect setting are
enabled. Delays increase through 2, 4, 8, 16 and 32 seconds, capped at 60 seconds.
Reaching Receiving resets the delay. Manual disconnect suppresses automatic
attempts until an explicit Connect request or a successful radio-settings
replacement. Protocol, authentication, invalid-input and unsupported-firmware
errors require intervention rather than automatic attempts. Active handshake,
time-wait and stopping phases do not start another connection.

The deterministic policy test verifies backoff, its cap, manual suppression,
rearming, nonretryable errors, disabled behavior and monotonic-counter wrap.
The runtime suite and ARM64 production composition build pass. Private GIO
regression still receives both frames with exact raw logging; this does not
yet qualify automatic recovery across a real controller or BlueZ daemon restart.

Only Linux composition opts in through `cmake/TrailMateLinuxAprs.cmake`. ESP
source lists and PlatformIO configurations do not enable the feature. Shared UI
hooks are guarded by `TRAIL_MATE_LINUX_APRS`. APRS remains parallel to the selected
mesh RF protocol. Map labels must not show persistent callsigns; identity/source
details belong in Node info. The approved contact layout is the existing card.
