# RNS/LXMF production-path differential checks

This suite uses pinned official RNS 1.6.0 / LXMF 1.3.0 as independent producers,
consumers and signature/hash oracles. Test identities and keys are public fixed
seeds. It does not open a live Reticulum transport, transmit packets, or touch a
device's identities, SD card or serial port.

Run on Linux with OpenSSL, SQLite3, zlib, CMake and a C++17 compiler:

```sh
python3 -m venv .codex-build/rns-lxmf-reference
.codex-build/rns-lxmf-reference/bin/python -m pip install -r tests/rns_lxmf_interop/requirements-reference.txt
cmake -S tests/rns_lxmf_interop -B .codex-build/rns-lxmf-interop -DCMAKE_BUILD_TYPE=Debug
cmake --build .codex-build/rns-lxmf-interop --parallel 2
ctest --test-dir .codex-build/rns-lxmf-interop --output-on-failure
.codex-build/rns-lxmf-reference/bin/python tests/rns_lxmf_interop/run_reference_suite.py --build .codex-build/rns-lxmf-interop --output .codex-build/rns-lxmf-interop/results
```

For Windows-hosted Python driving WSL-built probes, add
`--wsl-distribution Ubuntu-24.04` to the suite runner. It converts executable
paths and supplies their Windows paths separately for binary provenance hashes.
Do not share an in-progress build directory between implementation and review.

## What is checked

- Production Token helpers with both 32-byte AES-128 and 64-byte AES-256 keys,
  the existing fixed 64-byte overloads, block and packet boundaries, empty and
  large payloads, undersized outputs, invalid keys, bad HMAC, malformed padding,
  wrong keys, plaintext and truncation. The OpenSSL and software AES targets each
  run 146 differential cases. Software AES still uses OpenSSL hashing in this
  host target; it does not certify the ESP mbedTLS backend.
- The actual ESP GROUP send method and receive branch are extracted during
  CMake configuration and compiled with shared software AES. Twenty upstream
  cases verify encryption, reverse signature/hash identity, no wire plaintext,
  both key modes, missing/wrong keys, unconfigured groups, tampering and
  truncation. The final application callback and hardware I/O are collaborators.
  Another 98 send-boundary cases use upstream `RNS.Packet.pack()` as the MTU
  oracle, including AES padding, UTF-8 byte lengths and binary header changes.
  They compare acceptance and reverse signatures/hashes rather than assuming
  one content limit applies to all message shapes.
- The actual ESP Wi-Fi admission function and pending DirectPacket receipt
  branch use the production delivery ledger and an OpenSSL verifier. Sixteen
  cases cover both TCP/Auto bearer enum values, implicit/explicit proof shapes,
  forged-first/valid-later behavior, unsolicited proofs and exactly one Delivered
  notification. Socket framing, IFAC, Auto UDP queues and complete adapter
  dispatch are outside this extracted-branch test.
- Shared LXM parsing and signature/hash domains: the original eight-envelope
  baseline, fourteen nonminimal MessagePack cases, and 135 combinations of
  optional-field types and raw-four versus canonical-five signing domains.
  Fifth-field stamps are excluded from the canonical message ID and signature.
  The binary stamp cases do not assert proof-of-work validity or delivery costs.
  Additional18 structure/string cases and36 key-semantics cases are replayed
  through the shared probe and again as54 cases through the actual Linux path.
  These cover duplicate primitive/numeric-equivalent keys, exact uint64/float
  distinctions, NaNs, extension keys, valid recursive array keys with upstream
  overwrite/order behavior, invalid UTF-8 strings and six/seven-element LXM
  arrays. Four fields retain raw signing bytes; longer arrays sign the canonical
  first four while every trailing element is structurally validated.
- Actual Linux `decodePropagatedText` / `encodePropagatedText`, OpenSSL and
  SQLite-backed identity: 175 cases include ordinary fields, tickets, telemetry,
  the encoding/type matrix, bad signatures/ciphertext and critical custom-field
  keys encoded as signed-positive integers or equivalent integral floats.
  The reverse test currently records
  base-key encryption; advertised-ratchet selection is a separate requirement.
- GROUP key ownership against an injected backend, plus seventeen real SQLite
  lifecycle cases with separate processes, SQL-trigger write failures, rotation,
  deletion, failed factory-reset rollback, successful reset and rejection of
  late old-process writes. These do not certify ESP NVS power-loss behavior.
- Actual ESP periodic/manual announcement entry, encoding, target collection
  and targeted dispatcher with the real scheduler/plan, TCP generation method
  and Auto peer/reconnect generation blocks. Twenty scenarios cover offline
  purposes, late readiness, independent TCP interfaces, reconnect during send,
  Auto slot reuse, bounded failure, full target capacity, sleep, configuration,
  anonymous operation and clock/generation wrap. Official RNS validates every
  captured announcement. Readiness, socket/radio acceptance and OpenSSL signing
  are collaborators; the full async connector, C6 transport and physical sleep
  controller remain separate integration gates.
- Eleven input controls compile the actual Group-save UI prefix and domain
  name policy. UTF-8 names fit the 31-byte storage limit or return an error
  before key persistence/config editing; valid ASCII, Chinese and emoji edges,
  invalid sequences and overlength names are covered. This is a headless input
  boundary check, not rendered UI or complete save/delete lifecycle acceptance.

All native targets enable ASan/UBSan. Envelope/proof host verification uses
OpenSSL. The older embedded Ed25519 C backend has separately observed signed
shift UBSan diagnostics; these targets do not establish that backend as
sanitizer-clean.

The parser's additional live map control/entry/replay metadata has a64KiB
logical budget, charged uniformly across32/64-bit builds and shared by nested
maps; sibling maps release their charge. Payload/canonical-output limits remain
3MiB and structural depth32. The flat-map metadata limit is1021 entries after
control/replay reservation. A separate native test covers that limit, shared
nested/sibling budgets,500KiB streamed keys, depth boundaries, and each new
metadata/control/replay allocation failing through the real host nothrow
allocation hook. Those allocation failures return parse failure. Existing
`RuntimeByteBuffer`/resource allocation failures remain part of F08; this test
does not certify them as safe on an ESP build without exceptions.

The same test links the production wire helpers and verifies signing material
and message hashes against independent OpenSSL SHA256. Faults at either required
map-metadata allocation reject signing; a third allocation is never requested.
This reproduces and guards against a second validation failure returning success
with an all-zero hash. Standalone hashing uses the same expected hash.

The runner retains complete commands, terminal exit codes, binary hashes,
production source hashes before/after, oracle versions and detailed JSON cases.
CI uploads these results. Passing the suite establishes its stated host scope;
full TCP/LoRa/Auto ingress, durable inbox commit, resource memory budgets,
recipient stamp work, discovery, healthy long links and physical-device
interoperability still require their own evidence.

## Discovery and draft retention

Discovery coverage compiles the actual ESP known/unknown request entries and
routing with the shared path manager/transport/wire builder. Fifteen cases cover
LoRa-only and dual carriers, offline-to-ready transitions, accepted-carrier
fallback, cooldown/retry, invalid destinations and explicit IP-only controls.
Official RNS unpacks and checks every emitted request. A native UI test compiles
the actual send-action, failure mapping, retry notice and compose-completion
entries with the real conversation mapper; service and navigation are controlled
collaborators. It verifies draft retention on failure/timeout, normal readiness
and other-protocol controls, and closing only after successful acceptance.
Verified announce arrival, complete delivery and rendered UI remain separate gates.

## GROUP configuration lifecycle

The Linux GROUP oracle drives the real receive/authenticate/materialise,
deferred-author, commit and signed Token send implementations. Fifty-two
scenarios cover both key sizes, ordinary fields, wrong/missing/invalid keys,
signature and ciphertext tampering, ignored authors, rejected/throwing inboxes,
pending duplicates, author recall/expiry/wrap, four deferred packets, 32 pending
business acceptances, text boundaries and rotation without resetting the owner.
Official RNS decrypts new-key output, rejects it with the old key and verifies
the author signature/message hash. Peer lookup, inbox and carrier dispatch are
controlled collaborators in that oracle.

The Linux app CMake project additionally runs
`linux_reticulum_group_worker_32` and `linux_reticulum_group_worker_64`. Each uses
two isolated processes and real workers, TCP framing, key-store import/cache
refresh/delete, ChatService and SQLite incoming persistence. Its relay explicitly
accepts replacement connections after configuration reapply. Physical radio is
disabled. The changed C++ runtime/storage/service paths are instrumented with
ASan/UBSan; other static-library dependencies keep their existing flags.

The proof-ingress oracle covers 27 cases across real Arduino TCP HDLC/IFAC
send/read, packet-priority classification, QueuedPacket/RingBuffer enqueue/poll,
and the Auto UDP receiveData/queue/poll path for a discovered peer. Official RNS
generates complete TCP frames and UDP packets; outgoing TCP bytes must match its
HDLC/IFAC encoder. The actual admission gate, ordinary receipt branch, ledger
and ESP C Ed25519 verifier decide delivery.
Concurrent-pending controls ensure one proof only completes its matching
message, preserves the other pending receipt and delivers each exactly once.
Socket readiness/time, Auto discovery
and the final notifier remain collaborators; full dispatcher, C6 and physical
network behavior are outside this probe. C++ transport/queue/proof code uses
ASan/UBSan, and the legacy C verifier uses ASan with its separate strict-shift
UBSan limitation retained.

GROUP metadata keeps the existing `AppConfig` layout and TMS representation.
Shared keys live in four versioned `rt_group/group_keyN` secret records, each
bound to the complete 16-byte destination. They are isolated from Team,
Meshtastic and MeshCore keys. The group Settings UI accepts 64 or 128 hex digits;
a blank key retains an existing key. A new valid key rotates the same record.
Group deletion removes its key, and factory reset clears the namespace and
blocks late writes on Linux. Legacy groups without a key fail closed with
`ChannelKeyMissing`; they never fall back to plaintext or another key owner.
Metadata-only configuration backups do not export these private records.
The `proof_dispatcher` extension runs the complete production
`processOneRadioPacket` with real `makeRuntimeBudget`, parser, packet router,
PathManager deduplication and the production packet-filter capacity. Its
180 official-wire cases repeat the carrier matrix in screen, sleep, saver,
Nomad request and active-call phases. The dispatcher always runs; separately
reported `admitted` values describe only Wi-Fi gate eligibility. Twenty-four native
controls check current-call Link traffic, unrelated Links, non-Proof traffic,
non-Single proofs, other receipt kinds and foreign transport instances; an
Announce control preserves the upstream exception. Unrelated business/discovery
handlers, UI state, sockets and Auto discovery remain explicit collaborators.
This does not certify C6, physical networking or durable application storage.

The `announce_clock` target combines the actual ESP clock selection and
`sendAnnounce`, the actual Linux builder/identity, the shared persistent floor
and the real SQLite settings backend. Each emission starts a separate process.
The 35-case oracle feeds signed wire through official RNS path selection and
old replay controls. It covers unsynchronized reboots, lost/corrected UTC, same
second and startup/wrap ordering, failed reads/writes, corrupt/wrong-type/short
records, truncated-key collisions, exhaustion, settings reset and identity
restore. The floor is bound to the full local destination and retained with
the identity across configuration reset/import. No message timestamps are
changed. Real ESP NVS power loss and its provider mapping require separate
evidence; SQLite restarts do not establish that hardware property.

`clock_nvs` composes the real strict ESP blob reader/writer and commit helpers
with the clock owner and an explicit staged/durable NVS API simulator. Its
20 native controls exercise missing namespace, read/open/set/commit errors,
zero output on failure, notification discipline, recovery and record binding.
`path_response` adds 32 official-wire request/response cases through actual
handler, encoder, shared targeted dispatcher and duplicate/remember blocks.
It checks same/new-tag bursts, separate carrier budgets, aspect sharing,
failed sends, no broadcast fallback, later discovery and clock wraparound.
The 25 `path_response_budget` assertions cover capacity/debt/rollover and
independently calculated airtime golden bounds. Physical airtime and complete
socket/bootstrap/runtime integration remain separately stated scopes.
The airtime grid compares all162560 combinations of supported SF/BW/CR and
RNode payload lengths1–508 against the pinned RadioLib7.4.0 SX126x LoRa
calculation (MIT license retained). It includes the SF5/6 special coefficients;
the320 production500-byte controls remain distinct from the full helper grid.
