# Radio/APRS contracts

Status: interface review approved; Linux implementation and engineering deployment
are in progress. Stable production radio interoperability remains unqualified.
See [implementation status](../../docs/engineering/aprs-implementation-status.md).
Initial production scope is **Linux only**. ESP32 is not enabled or integrated.

## Contract surface

| Header | Review surface |
| --- | --- |
| [communication_types.h](include/radio_aprs/communication_types.h) | Typed mesh/Reticulum/APRS addresses, conversation key and provenance for messages, contacts and map positions |
| [radio_packet_port.h](include/radio_aprs/radio_packet_port.h) | Packet discovery/control, canonical frame ownership, readiness/capabilities, TX evidence and asynchronous events |
| [radio_adapter.h](include/radio_aprs/radio_adapter.h) | Compiled adapter registry, BLE central port, worker event views, accepted-time port and raw diagnostic sink |
| [aprs_settings.h](include/radio_aprs/aprs_settings.h) | Versioned APRS settings: identity, paths, positions, messaging, beacon schedule, symbols, subscriptions, presentation and notification policy |
| [aprs_service.h](include/radio_aprs/aprs_service.h) | APRS actions/read model, separate message/receipt states and revisioned durable settings-store interfaces |

This module owns declarations, not concrete transports or UI. The UV-K10 Pro
adapter lives in `modules/radio_uvk10pro`, the APRS service in `modules/core_aprs`,
and the production Linux backend in `platform/linux/common`. Extensions,
Settings, Messages, Contacts and Map integration are included in the Linux
engineering build. The interfaces are source contracts, not a stable
dynamic-library ABI.

## Linux-only boundary

The interface target in [CMakeLists.txt](CMakeLists.txt) rejects non-Linux
systems and `ESP_PLATFORM`. Linux composition now includes it through
`cmake/TrailMateLinuxAprs.cmake`; the full feature is still under development.
There is deliberately no PlatformIO `library.json`, no reference from an ESP
source list, no ESP feature flag change, and no Bluetooth library dependency.

Linux application composition injects a BlueZ central backend. Do not add the
module to shared automatic module enumeration or
enable it from a board descriptor. Windows can compile declarations through the
standalone host-review target; this does not expose a Windows product feature.

Legacy phone BLE implementations and unused bridges have been removed from the
working tree. Platform compatibility and physical USB regressions remain
separate checks. APRS remains parallel to whichever existing mesh
protocol is selected; none of these interfaces accepts a selected MeshProtocol
or acquires the existing LoRa RF driver.

## Normative contract rules

- `communication::Protocol` is a new tag, not a persisted MeshProtocol value.
  An APRS address holds callsign plus SSID, or an explicit group addressee; never
  a hashed numeric node. Identical display names do not imply identical peers.
- `Provenance` separates APRS protocol, RF/Internet origin and BLE/TCP carrier.
  Changing radio MAC does not change a station/conversation identity. Its boot
  and monotonic capture fields are distinct from optional wall time.
- `Text<N>::size` is an explicit byte count no larger than N. Text is not
  implicitly NUL-terminated. Protocol fields are validated ASCII; display fields
  need validated UTF-8 boundaries. Empty local callsign is the unconfigured state.
- Settings validation must normalize/validate station callsigns and SSID 0..15,
  path counts, coordinates, field lengths, symbol combinations and active profile
  capability. It must reject enabling an unsupported Internet/gateway route.
  The type declarations do not implement those validators.
- Canonical packet bytes never include FCS. RX completeness and FCS evidence
  are separate facts. K10's 128-byte saturation is not evidence of completeness;
  its normalized TX limit is 126 bytes. The concrete adapter enforces those
  profile limits separately from this interface.
- Session token and request ID zero are reserved for unbound/invalid state.
  Request IDs are scoped to sessions; attempts identify the producer's job
  generation. Accepted submissions copy their input before returning; repeated
  identical request/attempt admission must not retransmit. Conflicting reuse
  must be rejected. Retained buffers and all queues must be bounded.
  The K10 implementation keeps 32 recent TX receipts. Once receipts retire,
  requests at or below its retired request-ID floor are rejected, never replayed;
  producers use increasing transport request IDs within a session. This bounds
  deduplication memory without imposing a 32-packet lifetime on a connection.
- RX event handles retain service-owned bytes until release, even after a link
  stop. A failed borrow clears its output. A handle is released exactly once.
  Old callbacks cannot complete a new session; admitted immutable history keeps
  its original provenance instead of being relabeled as a new observation.
- BLE event bytes are borrowed by one worker until its next backend poll. The
  worker passes them to `IRadioAdapter::onBleEvent`; adapters cannot retain those
  pointers. The diagnostic sink copies before returning and never blocks.
- UUID octets use displayed/network order. A backend owns SDK byte-order/handle
  conversion. Scan observations are candidates, not authenticated model identity.
  ScanComplete/EndpointDiscovered/DiscoveryComplete are separate from successful
  subscription and protocol handshake.
- Monotonic deadlines have a horizon below half the uint32 range; comparisons
  must handle wrap. Accepted UTC is optional and must fit the radio's wire range
  before a time-synchronizing handshake. Missing time does not authorize zero.
- `AcceptedByRadio` cannot be converted to `AprsAcked`. BLE writes, command
  results and remote APRS ACKs are different levels of evidence. A timeout after
  writing can be OutcomeUnknown; cancellation cannot retract a submitted packet.
- `Quiesced` follows callback/operation drain; plugin stop does not power off the
  handheld. Native adapter instances are registry-owned, not downloaded code.
- `requestSettingsReplace` is admission only. `SettingsCommitted` is the durable
  outcome. The store's compareExchange uses an expected revision, commits the
  full value atomically and durably, and reports conflict explicitly. Never dump
  raw structs as a wire format; schema version 1 is not aprs-weave wire version 13.
- Message text, map positions and contact outputs retain typed source/address.
  Unknown/truncated radio packets must not create authoritative positions or
  automatic ACKs. Remote station observations are never local GNSS fixes.

## Settings reference mapping

The companion `aprs-weave` project is a behavior reference, not a linked build
dependency. Field shapes/defaults were checked against these repository paths:

| Reference | This contract |
| --- | --- |
| `include/weave/config.hpp` | Local callsign/SSID, independent RX/TX permission, APRS-IS endpoint/filter and explicit gateway controls |
| `include/weave/own_position.hpp` | Manual/local-GNSS/saved source selection and ten saved positions |
| `include/weave/beacon_settings.hpp` | Eight path entries, five 60-byte statuses, rotation, ambiguity and motion/altitude/messaging flags |
| `include/weave/beacon_schedule.hpp` | Manual/timed/smart mode and three smart profiles with named knots/degrees/ms units |
| `include/weave/messaging.hpp` | 67-byte text, separate five-byte protocol ID, six-attempt reference default and independent durable local ID |
| `include/weave/message_groups.hpp`, `bulletin_subscription.hpp` | Five group addresses and eight bulletin subscriptions |
| `include/weave/symbols.hpp` | Four reference presets: /[, /b, />, YY |
| `include/weave/station_display.hpp`, `notification_tracker.hpp` | Station category/destination filtering and message/group/bulletin/report notification policy |

Do not migrate Core2 panel configuration, audio/PTT calibration, Wi-Fi credentials
or duplicate Linux-wide timezone/font/unit settings into this module. Linux uses
its existing services for those concerns. Retry timings, richer station details,
validation error rule IDs and persistent encodings still need implementation
review; field declarations are not validation or UI acceptance.

## Verification and review order

Standalone native C++17 declaration/default tests and configure-only platform
selector tests:

```sh
cmake -S tests/radio_aprs_contracts -B .codex-build/radio-aprs-contract-review
cmake --build .codex-build/radio-aprs-contract-review --config Debug
ctest --test-dir .codex-build/radio-aprs-contract-review -C Debug --output-on-failure
```

Each header compiles in its own translation unit. Tests check abstractness,
source/address separation, radio-vs-APRS receipt types and safe settings defaults.
The platform fixture intentionally changes the selector after native compiler
discovery; it verifies CMake acceptance/rejection, not a Linux cross-ABI build.
These declaration and selector tests do not prove implementation buffer lifetime,
durability, BlueZ behavior, RF traffic or hardware interoperability. Their
separate evidence is tracked in the engineering acceptance matrix.

The approved review order was identity/provenance -> packet admission/ownership
-> adapter/backend events -> settings schema and persistence -> read-model/actions.
Implementation follows that boundary; see the current acceptance matrix for
remaining product and hardware qualification.
