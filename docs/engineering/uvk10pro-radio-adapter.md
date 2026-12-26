# UV-K10 Pro first radio adapter

Status: proposed adapter profile and implementation acceptance plan.
Initial production scope is Linux only. Interface and visual review are approved;
the K10 core and Linux backend are now under implementation. See the
[implementation status](aprs-implementation-status.md) for current tests and
remaining work. Hardware qualification is still pending.
Date: 2026-11-30. Parent design:
[external radio adapters and APRS](radio-packet-interface-aprs.md).

## Evidence and scope

The companion `aprs-weave` workspace contains the user-provided official Android
APPs, CPS 0.56 and firmware, recovered protocol notes, offline codecs/emulators,
and a compiled Core2 RX probe. They are evidence inputs, not a production library
dependency or an accepted Trail Mate board port.

| Evidence | What it supports | What it does not establish |
| --- | --- | --- |
| Android APP 1.1.0-64, 1.1.0-68, 1.2.0-12 static analysis | K8 BLE profile, handshake, APRS TX formatting | Phone APP does not consume the recovered radio RX indication |
| CPS 0.56 decompilation | Publish-container XOR/CRC, settings layout, command formats | Arbitrary modified firmware acceptance |
| Recovered Chinese v8.01.49 and original Thumb routine execution | RX indication 0x02E1, 0x0323 mode, setting load, normalized RX data and truncation | Physical RF decoding, module GATT routing or real Bluetooth interoperability |
| Core2 probe build | Scan/connect/handshake/receive implementation compiles in an isolated Arduino application | Full Trail Mate budgets, NimBLE/IDF backend or hardware success |

Firmware identity:

- Publish file: `K10PRO_CHI_v8.01.49_publish.bin`, 120,830 bytes.
- Publish SHA-256: `e9f1779cb1017aeba22dd5d5299c351399bb0ee409ed72e45b7bc203e30f50fd`.
- Decoded image: 120,812 bytes, base 0x08002000.
- Decoded SHA-256: `5f548e8be22ae5547e542a571dc3acfb164f77772abc9222db34072bcdec42d3`.
- Unchanged decode/repack reproduced the publish file byte for byte.

Initial known protocol profile: this exact 8.01.49 layout. Hardware qualification
is still pending. Do not accept every numerically later firmware as equivalent.
Other versions may be logged as unqualified; TX remains unavailable until tested.

## Adapter identity and limits

Proposed driver ID: `radio.uvk10pro`; common interface version: 1.
Packet format: raw AX.25 without FCS at the application boundary.

| Capability | Profile contract |
| --- | --- |
| Link | BLE Central to the explicitly selected handheld |
| RX | 0x02E1, device-checked FCS omitted from delivered bytes |
| Max normalized RX | 128 bytes; N=128 is possibly truncated |
| TX wire input | 1..128 AX.25 bytes including a two-byte FCS |
| Max normalized TX | **126 bytes without FCS**; compute APRS information capacity after variable AX.25 addresses |
| TX first milestone | Disabled; later 0x02DD/0x02DE requires separate on-air evidence |
| RF RSSI / SNR / DCD / on-air completion | Not supplied by the recovered receive/submit contract |
| Frequency programming / flash update | No ordinary packet-port operation; separate maintenance work only |
| Handshake time | Can enter an RTC counter-write path; require an accepted UTC value, not a fabricated zero |
| Authentication | Normal unlocked profile first; report radio lock separately from BLE pairing |

FF12 is also used by another APP protocol profile. Service UUID alone does not
identify UV-K10 Pro. The user selects the model and peer; use address type and
bounded firmware identification as well. Do not scan and connect to the first
matching UUID or a loosely matching device name.

## GATT and K8 wire format

| Purpose | UUID |
| --- | --- |
| Service | 0000ff12-0000-1000-8000-00805f9b34fb |
| Host write | 0000fff2-0000-1000-8000-00805f9b34fb |
| Preferred notification | 0000fff3-0000-1000-8000-00805f9b34fb |

Discover characteristics and properties every connection. Register the callback
and verify CCCD subscription before handshake. Prefer acknowledged writes when
the characteristic supports them; otherwise use the supported write mode with
bounded pacing. Split by negotiated MTU-3. ATT fragments are not K8 frames.

K8 integers are little-endian:

```text
AB CD | body_length:u16 | type:u16 | payload_length:u16 | payload | crc:u16 | DC BA
body_length = payload_length + 4
total_length = payload_length + 12
```

CRC covers type, payload length and payload only: init 0xFFFF, reflected
polynomial 0x8408, final XOR 0xFFFF; check value for ASCII 123456789 is 0x906E.
Validate header/declared lengths/footer/CRC before publishing an event. Aggregate
partial notifications and separate concatenated frames in a fixed workspace.
Record raw data before semantic filtering when diagnostics are enabled.

## Connection and RX state machine

```mermaid
stateDiagram-v2
    [*] --> Disabled
    Disabled --> Idle: adapter enabled and backend admitted
    Idle --> Scanning: selected peer / connect request
    Scanning --> Connecting: exact peer found
    Connecting --> Discovering: BLE connected
    Discovering --> AwaitingTime: GATT subscribed, UTC unavailable
    Discovering --> Handshaking: GATT subscribed, UTC accepted
    AwaitingTime --> Handshaking: accepted UTC available
    Handshaking --> ForwardingRequested: valid 02BD and 0323/01 written
    Handshaking --> AuthenticationRequired: radio lock flags
    ForwardingRequested --> Receiving: valid complete 02E1
    Receiving --> Receiving: next valid 02E1
    ForwardingRequested --> Idle: disconnect / new generation
    Receiving --> Idle: disconnect / new generation
    Idle --> Disabled: stop and quiesce
```

Backend-unavailable, suspension and errors are explicit snapshot reasons rather
than a fake connected state. Quiet RF does not make ForwardingRequested a failure
or prove that the mode has been acknowledged. There is no invented 0x0324 ACK.

Sequence:

1. Confirm radio-side Bluetooth and current channel/VFO APRS RX are enabled.
2. Acquire the single central host, connect the selected peer, discover FF12,
   validate FFF2/FFF3 and subscribe FFF3.
3. Obtain accepted UTC representable in the wire uint32 seconds field. A
   handshake with UTC=0 is not a proven non-mutating
   sentinel: firmware 0x08002D68..6E consumes the request UTC, and 0x0801A1B4
   contains a counter-write path at RTC base 0x40002800. Keep location-valid=0
   unless a separately designed radio-location synchronization feature is enabled.
4. Send 0x02BC, payload=24: random uint32 session magic, uint32 UTC seconds,
   then zeroed location-valid/sign/reserved/location/height fields. Await 0x02BD.
5. Validate at least 52 payload bytes. Read the version as a bounded 16-byte
   C-string field, preserving raw bytes for diagnostics. Do not require all bytes
   after its first NUL to be zero. Password/start-lock flags at offsets 16/17
   cause AuthenticationRequired; parameter version is at offset 18.
6. For the accepted profile, send 0x0323 with payload 01. No dedicated response
   exists. Mark ForwardingRequested, not RX confirmed.
7. Dispatch asynchronous 0x02E1 immediately to packet normalization. Never leave
   it in the pending command-response queue as the official APP does.
8. On disconnect/suspend/loss, invalidate callbacks and partial framing using a
   new session generation. Reconnect/discover/subscribe/handshake/re-enable; do
   not reuse a cached characteristic, magic or remembered mode.

Candidate enable frame, offline verified but not yet accepted on hardware:

```text
AB CD 05 00 23 03 01 00 01 B2 DC DC BA
```

Sending the same command with payload 00 selects mode 2. A later radio-side
Bluetooth toggle can reset the mode to 1. Reapply 0323/01 only within a valid
new connection/profile; never assume mode 3 survives restart or a mode change.

### RX indication

0x02E1 payload is exactly 132 bytes:

| Offset | Size | Meaning |
| ---: | ---: | --- |
| 0 | 2 | N = min(received AX.25 length without FCS, 128) |
| 2 | 2 | Reserved; not initialized by the recovered function |
| 4 | 128 | First N bytes are data; unused bytes are not initialized here |

For N outside the admitted range, reject semantic publication and retain the
diagnostic record. For N=128, emit PossiblyTruncated. Do not publish a normal
APRS message, automatic ACK, authoritative position or gateway copy from that
frame. For shorter admitted frames on the known contract, record device FCS
provenance; host validation of K8 CRC is a separate fact.

Recovered path: FCS check/length subtraction at 0x0800420C, foreground receive
handling at 0x08004CA0, call at 0x08004CC0, RX wrapper at 0x08003644, transport
route 2 through 0x0800361C to 0x0801B1DC. UART data output uses 0x40004800. The
radio module's conversion of those bytes into FFF3 notifications has now been
observed on stock 8.01.49 using an independent PlutoSDR RF burst and Windows
diagnostic central. The exact capture passes adapter replay; direct Linux
central acceptance remains open. See [hardware validation](uvk10pro-hardware-validation.md).

### Radio-side enable setting

The second gate is the radio Bluetooth master byte: NVM 0x1301C (general block
0x13000, offset 28), loaded to RAM 0x20002404. Firmware also requires mode byte
0x20000162 to be 3. Raw CPU tests covered loading 0/1/255 and mode controls.

Normal connect performs no settings reads/writes. If enabled Bluetooth is needed
to establish a connection in the first place, configure it on the handheld.
Channel APRS RX is record offset 61 in the recovered 64-byte channel/VFO layout.
Tell the user what to configure rather than guessing the current record.

A later maintenance UI may use 02C3/02C4 reads and 02C5/02C6 normal writes with
the current handshake magic, read-modify-write, readback, restart and reconnect.
Parameter operations can change radio runtime state and do not immediately
apply ordinary settings to the RX RAM gate. Keep them out of the RX connection
state machine and out of the APRS service.

## Measured receive-enable sequence on 8.01.49

The successful physical receive trial used this sequence:

1. Confirm radio Bluetooth is enabled and APRS RX is enabled in the selected
   channel/VFO record. These are persistent radio prerequisites; routine
   connection does not rewrite NVM or change its tuned frequency.
2. Connect the selected peer, discover service FF12, subscribe to FFF3, and
   write the normal `0x02BC` handshake on FFF2 with accepted UTC and a fresh
   32-bit magic. Validate the `0x02BD` response, supported firmware and lock
   flags before advancing.
3. Write `0x0323` with one-byte payload `01` on FFF2 to request runtime
   forwarding. This write alone is not receive evidence.
4. On a valid RF AX.25 packet, receive a CRC-valid K8 `0x02E1` notification
   from FFF3. In the measured trial its 132-byte payload contained N=42 and
   exactly the transmitted AX.25 bytes without FCS. Reserved bytes and unused
   padding were nonzero and must be ignored.

The diagnostic listener disabled forwarding with `0x0323/00` before
disconnecting. Every fresh connection repeats the handshake and runtime
forwarding request. Linux controller interoperability remains a separate gate
from this measured stock-firmware sequence.

## Later TX slice

Submit only canonical complete AX.25 frames without FCS, up to 126 bytes. The
adapter adds FCS and packs 02DD payload=132: length including FCS, reserved zero,
128-byte padded data area. The full K8 request is 144 bytes.

Serialize TX: 02DE has no caller request ID. A zero result can support only
AcceptedByRadio, never OnAirComplete or remote APRS delivery. The official APP
even treats an empty 02DE payload as success; do not copy that shortcut without
a qualified firmware fixture. The decoded 8.01.49 handler emits a result payload.

After a timeout or disconnect following a write, report OutcomeUnknown. Do not
advance to another request that a late uncorrelated 02DE could falsely complete;
invalidate/reconnect the session first. The APRS service owns any later retry
with the same APRS message ID and a new transport attempt. Cancellation does not
promise to withdraw an already accepted RF transmission.

## Acceptance corpus and hardware gates

Port the existing K8 golden vectors and emulator-derived payload fixtures to
portable C++17 tests. Include split/coalesced notifications, garbage, mismatched
lengths, CRC/footer corruption, bounded resynchronization, uninitialized padding,
short/locked handshakes, firmware version parsing, mode without ACK, stale
callbacks, exhausted rings, 128-byte saturation and stop/reconnect.

Host-level contract tests must prove RX frame ownership, immutable session
tokens, no settings/TX command in RX-only mode, no phone-service startup under
any mesh mode, and no fake UTC when time is unavailable. The Trail Mate adapter
must not inherit the standalone probe's large stack-local logging buffers.

Physical RX acceptance requires raw timestamped FFF3 notification logs, full K8
CRC validation and known AX.25 payload correspondence with another radio's
transmission; zero capture loss and successful reconnect are separate controls.
Record model, firmware, Linux target build, BlueZ/controller versions, negotiated
MTU, process memory, queue losses, worker latency and existing RF/UI impact.

Only after that gate add receive parsing/stations, then user-enabled manual TX
with a separate receiver proving on-air content. No smartphone APP connection,
APRS-IS, automatic gateway, radio firmware modification or whole-device endurance
acceptance is implied by the first plugin.
