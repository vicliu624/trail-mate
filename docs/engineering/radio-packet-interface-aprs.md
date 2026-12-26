# External radio adapters and APRS integration

Status: design approved; Linux-only implementation is in progress. The abstract
interface and Cardputer Zero visual checkpoints have been reviewed. Track actual
deliverables, missing integration and verification in the
[implementation status](aprs-implementation-status.md).

Date: 2026-11-30. Source baseline: `00a606ffb216243933d47e8d4959f3f48bc7afaf`.
The first adapter is UV-K10 Pro. Its protocol and evidence boundaries are in
[the adapter design](uvk10pro-radio-adapter.md).

## Product decisions

1. Trail Mate owns APRS parsing, messages, station observations, beacons and UI.
   A radio adapter owns the manufacturer's link and packet protocol.
2. Bluetooth is intended for connecting external radios. Meshtastic/MeshCore
   phone-app GATT services are not part of this product direction. Keep their
   over-the-air mesh protocols; do not start their phone BLE servers as a fallback.
3. The Extensions screen exposes radio adapters, but native adapters are initially
   compiled into firmware. Resource-pack installation is not executable loading.
4. APRS is independent of the currently selected mesh protocol. Do not add it to
   `MeshProtocol` merely to obtain a Bluetooth lifecycle or a numeric peer ID.
5. Implement an RX-only vertical slice first. Transmission, APRS ACK/retry and
   automatic beacons follow separate validation gates. APRS-IS/iGate are later
   capabilities, disabled until explicitly implemented and configured.
6. Enable this feature only on Linux. ESP32 and other embedded targets remain
   disabled, without radio/APRS UI entries or Bluetooth role changes.
7. Messages, maps and contacts must distinguish APRS sources while retaining real
   callsign/SSID identities. Old phone BLE removal is accepted subsequent work,
   not part of the abstract-interface checkpoint.

These decisions do not assert hardware interoperability. The companion Core2
probe has compiled and protocol routines have been emulated; RF-to-BLE reception
on a real UV-K10 Pro has not yet been accepted.

## Existing source and its implications

The repository-wide dependency rules in
[the layout specification](../specification/REPOSITORY_LAYOUT_ARCHITECTURE_SPEC.md)
apply: apps compose, modules provide portable behavior, platform code adapts the
SDK, boards describe hardware, and build entrypoints remain thin.

| Area | Source inspected | Current contract | Integration consequence |
| --- | --- | --- | --- |
| Extensions | [page runtime](../../modules/ui_shared/src/ui/screens/extensions/extensions_page_runtime.cpp), [pack API](../../modules/core_sys/include/platform/ui/pack_repository_runtime.h) | Catalog, resource compatibility, archive download/install/uninstall, installed records | Add a distinct built-in adapter catalog and lifecycle port; do not pass a radio driver through ZIP/resource installation |
| ESP phone BLE | [BleManager](../../platform/esp/arduino_common/src/ble/ble_manager.cpp), [header](../../platform/esp/arduino_common/include/ble/ble_manager.h) | Selects phone peripheral service by mesh protocol; `restartService` can deinitialize NimBLE; Reticulum has no phone service | Do not reuse this manager as the external-radio owner or inherit its protocol-dependent restart behavior |
| Actual Arduino build | [base config](../../platformio.ini), [source filter](../../platform/esp/arduino_common/configure_sources.py), [T-Deck config](../../variants/tdeck/envs/tdeck.ini) | Base disables BLE; source filter excludes `ble/`; several variants disable Central and Observer, with one connection | Presence of BLE source is not an enabled backend; introduce a deliberate central/scanning build profile |
| ESP-IDF build | [source list](../../builds/esp_idf/ESP_IDF_COMPONENT_SOURCES.cmake), [stub](../../platform/esp/idf_common/src/ble_manager_stub.cpp) | Selects a phone BLE stub in the inspected baseline | A real ESP-IDF central backend is required; adding an Arduino client alone does not enable production targets |
| Phone protocol core | [phone IO](../../modules/core_phone/include/phone/common/phone_io.h) | Portable phone-protocol byte views and sessions | Preserve code needed by other consumers; its existence does not make it the radio packet domain |
| Existing walkie feature | [voice packet types](../../modules/core_walkie/include/walkie/packet.h) | 8 kHz voice framing and a finite audio receive ring | This is not an external FM handheld/TNC plugin interface |
| Chat | [ChatService](../../modules/core_chat/include/chat/usecase/chat_service.h), [IMeshAdapter](../../modules/core_chat/include/chat/ports/i_mesh_adapter.h), [types](../../modules/core_chat/include/chat/domain/chat_types.h) | Numeric NodeId, mesh protocol partitions, Reticulum identity extensions, mesh actions | Reuse architectural patterns, not a fabricated callsign-to-NodeId conversion |
| Chat presentation | [identity](../../modules/ui_presentation/include/ui_presentation/chat/chat_identity.h), [snapshots](../../modules/ui_presentation/include/ui_presentation/chat/chat_workspace_snapshot.h) | Fixed snapshots, but conversation identity and protocol kinds remain mesh/Reticulum-oriented | Reuse rendering/layout patterns; typed APRS identity is needed before full shared-chat integration |
| Local location | [ILocationSource](../../modules/core_gps/include/gps/ports/i_location_source.h), [LocationService](../../modules/core_gps/src/usecase/location_service.cpp), [ESP adapter](../../platform/esp/arduino_common/src/gps/gps_service_api.cpp) | Portable fixes and events; the ESP wrapper restamps observation time at read time | Retain actual sample age before beaconing; do not treat every getter call as a new fix |
| Time | [ITimeAuthority](../../modules/core_gps/include/gps/ports/i_time_authority.h) | Monotonic time, epoch availability and source status | Use monotonic deadlines; qualify epoch for the radio handshake and user-visible timestamps |
| Map | [overlay source](../../modules/ui_map_runtime/include/ui_map_runtime/map_overlay_snapshot_source.h), [snapshot](../../modules/ui_presentation/include/ui_presentation/map/map_overlay_snapshot.h) | GPS/team projection, 32 bounded items, uint32 rendering IDs | Add an APRS station projection with collision-managed rendering IDs, not numeric mesh peer identities |
| Composition | [service bundle](../../modules/product_composition/include/product_composition/app_services_bundle.h), [target profile](../../modules/product_composition/include/product_composition/target_profile.h), [runtime](../../platform/esp/arduino_common/src/app_runtime_support.cpp) | Small service bundle; target capabilities; protocol-specific runtime/resource guards | Wire new services in the app shell; keep protocol logic out of board/build glue and large app facades |
| Linux | [Bluetooth scope](linux-bluetooth-scope.md) | Phone BLE is deferred; production does not require BlueZ | Linux radio BLE is a separate future backend, not an already available capability |

The GitNexus CLI returned usable cached `BleManager` symbol context, but keyword
search reported missing FTS indexes. The preceding full refresh did not finish.
This inventory is cross-checked against current source, not presented as a fresh
complete call graph. No existing production symbol is edited by this design.

## Architecture

```mermaid
flowchart TB
    Ext[Extensions: Radio adapters] --> Control[Radio link control and snapshots]
    AprsUi[APRS monitor, stations, messages, beacon UI] --> Aprs[AprsService]
    Gps[ILocationSource and ITimeAuthority] --> Aprs
    Aprs --> Port[IRadioPacketPort]
    Control --> Link[RadioLinkService]
    Port --> Link
    Link --> Registry[Compiled adapter registry]
    Registry --> K10[UV-K10 Pro protocol adapter]
    Registry --> Future[Future KISS / other radio adapter]
    K10 --> BlePort[IBleCentralPort]
    BlePort --> Host[Platform BLE radio host]
    Host --> Radio[External handheld]
    Link --> Diag[Bounded raw diagnostic capture]
    Aprs --> Journal[APRS journal and station store]
    Journal --> Views[APRS presentation adapters]
    Views --> AprsUi
    Views --> Map[APRS map overlay source]
```

Proposed ownership and locations:

| Proposed component | Location/responsibility |
| --- | --- |
| `core_radio_link` | Portable radio packet port, session state, capabilities, adapter registry contract, bounded frame/event ownership |
| `radio_uvk10pro` | Portable K8 framer, firmware profile, handshake and RX/TX command state machine; consumes an injected BLE central port |
| `core_aprs` | AX.25/APRS codecs, callsign identity, station observations, message/ACK/retry/beacon services, persistence ports |
| `aprs_presentation_adapters` | Maps APRS read models to toolkit-independent APRS/map snapshots |
| `ui_aprs_runtime` | APRS page command/event coordination and finite UI workspaces |
| `radio_aprs_contracts` | Current isolated abstract headers; no runtime implementation or production registration |
| Linux platform backend | Future BlueZ central/scanning/GATT implementation and connection lifetime; no phone peripheral server |
| `apps/...` | Construct the platform host, portable adapter/service and presentation bindings; apply target/product policy |
| `builds/...`, target profiles | Select the feature, SDK capabilities and budgets; contain no K8/APRS behavior |

Except for the abstract contract module, these are proposed components, not
existing implementations. Linux application composition will opt into the
feature after review. The contract module rejects non-Linux and ESP builds;
no PlatformIO manifest or embedded source-list registration is introduced.
The Core2 probe remains protocol evidence, not a production integration path.

### Extension lifecycle

Add a `Radio adapters` category beside resource packages. A descriptor contains a
stable driver ID, interface ABI version, display name, transport requirements,
supported packet formats and available firmware profiles. Availability distinguishes
known adapter, compiled adapter, backend available, enabled, paired and connected.

The UV-K10 Pro driver ID is proposed as `radio.uvk10pro` with interface version 1.
Its native factory is selected from a compiled registry. Enable/disable, select
peer, connect/disconnect and diagnostics use a radio-control port, not
`start_install_package`. Disabling a driver quiesces its session; it does not
delete executable code or change the handheld's power state. Closing Extensions
does not destroy an enabled background service.

Optional future downloadable profiles can contain validated data. They must not
load arbitrary executable code or grant TX/settings privileges beyond the
compiled adapter's capabilities. Dynamic native plugins are not an initial ABI.

### Bluetooth product policy

Create one radio BLE host owner. It owns initialization, central scan/connect,
GATT operations and quiescent shutdown. Model plugins never call global
NimBLE init/deinit. No phone GATT server or advertising fallback is instantiated
for Meshtastic/MeshCore/Reticulum modes under this product policy.

Initially support one selected external radio and one central connection. Phone
and radio simultaneous connections are not required, so there is no initial
need to increase the existing one-connection budget to two.

The active mesh protocol must not restart the radio host or select a radio driver.
Changing from Meshtastic to MeshCore can keep the same external radio session if
the application resource policy permits it. Concurrent LoRa and APRS reception is
a validation target, not an assumed RAM/latency guarantee.

Introduce a Linux-only radio feature selection and an injected BlueZ backend,
separate from legacy phone BLE flags. Do not change `TRAIL_MATE_ENABLE_BLE`,
embedded SDK roles, source filters or board profiles for this delivery. The
Linux backend is future implementation, not an existing dependency.

The user-facing Bluetooth control should operate the radio host in this product
configuration. Old `ble_enabled` phone preferences must not silently auto-connect
a newly introduced external radio. Migrate deliberately to a versioned
`RadioLinkSettings`, defaulting to no selected peer and RX-only. Keep old config
read compatibility until import/reset/HostLink migration is tested.

Firmware update, sleep, voice realtime preemption and low-memory admission need
explicit suspend/stop/resume calls to this owner. Existing code that disables a
phone manager for MQTT/maintenance does not automatically manage the new host.
Suspend is a runtime condition, not a rewrite of the user's enabled preference.

## Unified packet interface

The public contract is packet-oriented, not GATT-oriented. Canonical radio data
is `Ax25WithoutFcs`; APRS validates UI control/PID and interprets the information
field. An adapter removes/validates a carried FCS or records device-reported FCS
provenance. Unknown proprietary text or audio must not be advertised as raw
AX.25 without a real conversion/modem layer.

A serial KISS adapter can implement the same packet port later. Frequency,
power, memory programming and firmware update are optional maintenance/control
ports, not mandatory methods on the APRS packet port.

C++17 public shape (the compiled headers and normative rules in the checkpoint
README are authoritative; this excerpt is illustrative):

```cpp
struct ByteView { const uint8_t* data; size_t size; };
using SessionToken = uint64_t;
using RequestId = uint64_t;
struct FrameHandle { uint16_t slot; uint32_t generation; };

class IRadioPacketPort {
public:
    virtual ~IRadioPacketPort() = default;
    virtual void snapshot(RadioLinkSnapshot& caller_owned) const = 0;
    virtual SubmitResult requestConnect(const PeerBinding&, SessionToken) = 0;
    virtual void requestDisconnect(SessionToken, StopReason) = 0;
    virtual SubmitResult submitAx25(const TxRequest&, ByteView) = 0;
    virtual CancelResult cancelTx(SessionToken, RequestId) = 0;
    virtual bool pollEvent(RadioEvent& small_metadata_out) = 0;
    virtual bool borrowRxFrame(FrameHandle, ByteView& out) const = 0;
    virtual void releaseRxFrame(FrameHandle) = 0;
};
```

`RadioLinkService` implements this facade. A separate internal adapter contract
receives bounded worker steps, BLE events and admitted requests. App composition
injects `IBleCentralPort` and a small clock port exposing monotonic time plus an
optional accepted UTC fact. Bind that port to the application's time authority;
do not let the model adapter read or set global system/GPS state. The portable
adapter has no NimBLE, LVGL, filesystem, app-global or mesh-protocol dependencies.

Contract details to freeze before implementation:

| Contract | Required semantics |
| --- | --- |
| Submission | Nonblocking admission only. Accepted TX means bytes have been copied into bounded owned storage; caller views may then expire |
| RX ownership | Event carries metadata and a frame handle. Borrow is read-only until explicit release. Adapter unload must not free service-owned retained frames |
| Session token | New generation for connect/reconnect/suspend recovery. Late callbacks cannot complete a new handshake or TX. Previously admitted history retains its original provenance |
| Request identity | Session + request ID + attempt generation. Reusing an ID cannot enqueue a second RF transmission; conflicting bytes fail explicitly |
| Limits | Exact normalized max RX/TX lengths, truncation boundary, queue/storage limits and supported formats; reject oversize TX rather than truncate |
| Capabilities | Separate model support, firmware-profile evidence, backend availability, runtime readiness and operator TX permission |
| RX metadata | Monotonic capture time/boot context, adapter/session/peer, RF origin, BLE carrier, FCS provenance and completeness; optional RF fields stay absent when unavailable |
| Signal strength | BLE RSSI is link metadata, not the handheld's VHF/UHF packet RSSI |
| TX evidence | Distinguish locally queued, BLE-written, radio-accepted, radio-confirmed-air-complete and outcome unknown. Only emit the levels actually evidenced |
| Cancellation | Can cancel unsent work; cannot promise to retract a frame already submitted to the handheld |
| Loss | Explicit queue/parse/capture loss counters and events. Do not turn an incomplete capture into a complete packet claim |
| Maintenance | Not implicitly invoked by connect, receive enable or APRS send. A future maintenance port has separate typed requests and application policy |

`RadioEvent` is a bounded tagged metadata event: state changed, capabilities
changed, RX frame handle, TX progress/result, loss, error or quiesced. Examples of
errors are BackendUnavailable, UnsupportedFirmware, AuthenticationRequired,
TimeUnavailable, Busy, NoCapacity, PeerDisconnected, ProtocolError and
OutcomeUnknown. Preserve model-specific details in diagnostics without requiring
the APRS core to interpret K8 numbers.

The first adapter exposes effective TX capability as false until the TX slice
is qualified. Having a known 0x02DD command is not TX acceptance evidence.

## APRS domain, messaging and presentation

### Identity and state

Use `AprsStationId` with normalized callsign and numeric SSID, and a separate
APRS addressee type for the fixed-width message field and future bulletin/group
semantics. Never hash callsigns into `chat::NodeId`, use zero as a fake peer, or
store callsigns in Reticulum hash fields.

Keep durable local message identity, APRS textual message ID and radio transport
request identity separate. The conversation key is local APRS station + remote
APRS station/domain, not the selected radio MAC. Switching adapter must not split
the same APRS conversation. RF/Internet ingress is message provenance, not a new
person identity.

An APRS service owns parse/encode, duplicate handling, ACK/REJ matching, retry
deadlines, heard/station observations and beacon scheduling. A radio adapter
never synthesizes an APRS ACK from its command response. Queued, submitted to
radio and APRS-ACKed have distinct states. An unknown TX outcome after disconnect
is not safe to blindly resubmit inside the adapter.

Adopt an APRS persistence port with bounded record and durability semantics.
Persist a newly received addressed message and its deduplication identity before
emitting a successful APRS ACK. Do not make a possibly truncated frame eligible
for ACK, automatic reply, authoritative station update or gateway forwarding.
Preserve unknown information bytes in the monitor rather than discarding them
because they are not displayable text.

`ChatService` is currently bound to `IMeshAdapter`, numeric IDs and existing
protocol partitions. APRS therefore has a separate domain read model, projected
into the existing Messages, Contacts and Map screens using typed identities and
explicit APRS provenance. Shared presentation/serialization migration is an
implementation step after interface review. A raw monitor is diagnostic UI,
not a replacement for integration into those existing screens.

### Local and remote position

Read local GNSS through `ILocationSource` and time through `ITimeAuthority`.
Do not use a UI demo/default location as a beacon source. Remote APRS positions,
objects and items populate an APRS station store and map overlay; they never
update the local GPS fix, motion/tracker state or system clock.

The current ESP `GpsServiceLocationSource::latestFix` stamps the getter time
into `observed_at_ms`; `GpsService::getData` separately exposes true age in
milliseconds. Before beacons, preserve the producer observation time or derive
it from a finite `GpsState.age`, rejecting unknown/stale ages. A repeated getter
must not make an old fix fresh. Add stale/disabled/demo/monotonic-wrap tests.

`SystemEpochTimeAuthority` currently reports an epoch validity threshold as
synchronization. Availability alone is not a proof of clock accuracy. Define the
accepted GNSS/system/manual time policy and expose it for the K10 handshake,
which can synchronize the handheld RTC. Never use an invented epoch/zero default
as a product workaround.

For maps, add an APRS overlay source and explicit station kind/style. Current
32-item snapshots need bounded selection/age policy and a visible truncated
indicator. Map rendering IDs can be allocated from an APRS namespace with
collision handling; they do not become the station's domain identity. Preserve
the real callsign key and APRS symbol table/code in the backing model.

### Existing APRS work

The companion `aprs-weave` repository supplies candidate portable AX.25/APRS,
message, station and beacon logic plus K10 protocol fixtures. Its public APIs use
C++20 `std::span` and its build uses GNU++20, whereas the inspected Trail Mate
Arduino base uses GNU++17. Port/audit a small toolkit-independent core and its
corpus through C++17 byte views; do not import the entire Core2 UI/audio/storage
bootstrap or change Trail Mate's toolchain as an incidental dependency.

RadioLib APRS/AX.25/AFSK exclusions in the current base are not a reason to enable
an embedded audio modem. K10 already provides decoded packet bytes. A future
audio/TNC adapter would be a separate implementation of the same packet port.

## Runtime, storage and resource bounds

One worker owns radio protocol/session state. BLE callbacks only timestamp and
copy into preallocated ring slots; they do not parse APRS, write storage, call
LVGL, block on serial logging, reconnect or invoke global BLE shutdown. Service
events carry handles, not borrowed callback pointers.

Candidate bounded Linux RX workspaces, requiring measurement:

| Storage | Candidate bound | Ownership |
| --- | --- | --- |
| Canonical frame pool | 8 x 512-byte slots plus metadata | Service-owned |
| Raw BLE ingress | 16 x 192-byte data slots plus metadata for negotiated MTU 185 | Fixed callback/worker ring; validate against actual negotiated MTU |
| Event queue | 16 small metadata events | Reserve control/quiesce capacity; explicit data-drop policy |
| K8 decoder/workspaces | Fixed capacity, at most 512-byte aggregate frame | Member or caller-provided workspace, not an ESP task-stack array |
| Diagnostic history | Bounded, optional | Independent drop count; incomplete evidence remains incomplete |

These numbers are proposals, not acceptance evidence. Never silently cut
normalized packets to fit a profile. Measure Linux process memory, queue pressure,
worker latency and impact on UI/current RF reception. Existing ESP memory guards
are historical source observations, not Linux budgets or authorization to enable
the feature on embedded targets.

On protocol ingress loss, invalidate the partial K8 stream and session; the RX
diagnostic milestone reconnects visibly. On logging-only loss, mark capture
incomplete without claiming loss-free evidence. Stop/suspend invalidates new
callbacks before releasing backend resources; emit Quiesced only after callbacks
and outstanding operations are drained. Do not free a frame still borrowed by a
consumer.

Persist small versioned `RadioLinkSettings` and `AprsSettings` through dedicated
ports. Defaults: no paired radio, RX-only, no automatic beacon, no gateway,
no automatic replay of pre-reboot TX. A callsign and SSID are independent of mesh
author/display identity. Bluetooth enabled is a radio-host preference; old phone
preferences do not silently authorize external-peer selection or transmission.

## Target and UI plan

Initial product UI:

- Extensions -> Radio adapters -> UV-K10 Pro: availability, enable/disable,
  peer selection, connect/disconnect, firmware qualification and diagnostics.
- For K10, disclose that connecting can synchronize the handheld clock. If
  accepted UTC is unavailable, show the time requirement rather than sending zero.
- Existing Messages, Contacts and Map show APRS provenance; APRS settings and
  beacon controls are added by milestone, with a separate advanced raw monitor.
- Regular screens show useful state and limits. UUIDs, magic values and K8 types
  belong in advanced diagnostics, not the normal connection flow.
- Meshtastic/MeshCore phone pairing UI must not reappear as a fallback. Keep
  existing mesh RF modes and USB/HostLink consumers independent.

| Target family | First scope |
| --- | --- |
| ESP with local BLE hardware | Disabled; no backend, source registration, settings or UI in this delivery |
| Core2 companion probe | Protocol laboratory only; no Core2 board/target was found in Trail Mate's inspected profiles |
| P4/Tab5 with C6 companion | Disabled; any future support requires separate authorization and backend validation |
| Linux | Sole initial product target; BlueZ implementation follows interface review |
| nRF52 | Disabled; no implicit central or phone peripheral fallback |

Choose the Linux Bluetooth controller and target build for hardware acceptance.
No embedded descriptor is promoted to tested central support by this work.

## Implementation slices and acceptance

| Slice | Deliverable | Acceptance gate |
| --- | --- | --- |
| R0a: current review checkpoint | Abstract ports, typed provenance, settings and ownership contracts only | C++17 standalone header/default checks; Linux selector checks; stop for user review |
| R0b: protocol implementation after review | Fake central, K8 codec/profile, replay corpus | Fragment/coalesce/noise/CRC/length, ownership, old generations, stop and saturation tests |
| R1: Linux radio-central backend | BlueZ diagnostic integration, no phone server, explicit lifecycle, bounded raw capture | Linux build; queue/latency evidence; scan/connect/subscribe/handshake/0323 and real 02E1 from a known RF packet |
| R2: Extensions + RX APRS | Built-in adapter entry, background lifecycle, monitor and bounded station model | Disable/close/reconnect/preemption tests; incomplete packets remain diagnostic-only; raw logs correspond to displayed RF data |
| R3: station map | Typed APRS keys/symbols/age and overlay source | No local GPS mutation; rendering ID collisions and 32-item overflow handled; bounded refresh |
| R4: manual TX + messages | User-enabled TX, adapter limits/FCS, per-request result, durable APRS IDs, ACK/REJ/retry and inbox | Separate on-air receiver evidence; no command ACK mistaken for APRS ACK; timeout/late response/cancel/storage-loss tests |
| R5: beacons | Fresh local fix, explicit station/path/comment, manual then automatic beacon policy | No fake/stale location, timestamp/units tested, airtime/admission policy and restart behavior verified |
| Later | APRS-IS, iGate, optional maintenance and additional radios | Separate network/forwarding/maintenance policy, transport provenance and validation; no automatic mesh/APRS bridge |

Review checkpoints before source edits: target selection; packet ownership and
capability units; replacing phone BLE composition; APRS identity/persistence;
freshness/time policy; hardware evidence. Run symbol impact analysis before each
implementation slice, report high-risk callers, and run the ESP stack guard for
BLE/config changes. Do not treat the incomplete cached graph used during this
inventory as that future change's impact approval.

## Linux restart and event delivery

On startup, the APRS service durably converts outgoing `Queued` messages to
`Paused`, and `Sending` or `WaitingAprsAck` messages to `OutcomeUnknown`.
Completed states and incoming messages retain their recorded status. Startup
fails if these recovery writes fail; a fresh process never automatically
replays an interrupted transmission. Recovery is idempotent across subsequent
restarts. This prevents stale progress indicators from implying an active job
or delivery evidence that the process no longer owns.

The Linux runtime coalesces read-model invalidations and updates to the same
message/request. It applies admission backpressure when queued commands plus
unread events reach half the event-ring capacity, leaving room for asynchronous
job progress. Settings completions remain distinct by request. A suspended-UI
test verifies every admitted settings request retains its completion, new work
is rejected with `NoCapacity` under pressure, and admission resumes after drain.

## Rejected shortcuts

- Treating a resource archive as a downloadable native radio driver.
- Appending APRS to `MeshProtocol` and hashing callsigns into NodeId.
- Implementing UV-K10 framing in LVGL callbacks or constructing its runtime in
  a board/build entrypoint.
- Starting Meshtastic/MeshCore phone BLE to obtain a shared Bluetooth host.
- Copying the Core2 Bluedroid probe and large automatic buffers into ESP hot paths.
- Reporting a BLE write, 0x0323 request, or 0x02DE result as remote delivery.
- Reusing raw GUI GPS/default coordinates or read-time timestamps for beacons.
- Claiming firmware emulation, an isolated Core2 image, or a hardware descriptor
  proves full Trail Mate RF/BLE coexistence.
