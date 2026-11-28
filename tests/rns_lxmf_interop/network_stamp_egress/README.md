# Network stamp egress integration

This isolated scenario exercises the G01 B successor. It does not overwrite the
accepted A1, configuration, C93 activation, shared call-runtime or QA caches.

The native targets execute:

- The fixed four-slot `NetworkStampEgress`, including public proof validation,
  original deadlines, bounded polling, key export only when Ready, and wiping.
- Actual Linux announce signing and the radio PR dispatcher, including enforcing
  rejection, a Pending response without replay/cooldown consumption, physical
  attempt pacing and cached proof reuse.
- Actual Linux Links/Calls with real identity storage and shared call runtime:
  the same signed envelope remains with its caller during Preparing; a final LR
  and real Link ID precede session/call publication; cancellation and transport
  loss retire the matching private preparation.
- Actual ESP ANN/PR/LR/call methods extracted without body changes. Hardware
  identity/RNG/X25519, settings and interface I/O have explicit native ports.
  Ed25519 signing, wire framing, link manager, LXST metadata/state and the shared
  call runtime execute their production implementations.
- Actual protocol-switch and router retirement bodies, the real router core and
  private B owner. Task pause, factory, unrelated mesh operations, GROUP sync and
  persistence are explicit ports. These controls cover active reuse, inactive
  cache/service disposal before construction, failure retention and cancellation;
  they do not accept GROUP import, hardware task synchronization or persistence.

`generate_esp.py` reads the existing peer fixture without editing it and records
production body/declaration hashes. Changes in that read dependency must be
rebound in a new source receipt. The executable's fixture class is not an ESP
layout claim. `abi.py` instead cross-compiles the complete actual class header
for installed S3 and RISC-V32 toolchains. Its `without-b` comparison removes only
the exact private B field block, holding all other current fields fixed.

`stack.py` uses the complete actual class declaration and unchanged extracted B
bodies with `-Os -fstack-usage`. Environment/helper callees remain unlinked
declarations. Its per-function frames do not establish a full firmware call
chain or physical stack high-water mark.

The `reference.py` oracle requires the pinned official RNS 1.6.0 environment. It
consumes actual native-emitted frames and runs official announce signature/stamp
and cost validation, PR enforcing/replay preprocessing, and LR validation with
X25519, HKDF and proof creation. Its receiving identity, register/send and watchdog
are isolated ports; sender return-proof handling needs separate coverage.

`network_stamp_cadence` uses the real owner and OpenSSL crypto at default PR
15.80078125 and LR 12.5 costs, with logical poll intervals of 50, 10 and 1 ms.
Every trial retains the original 15 s deadline and 32 detached/one curve limits.
Host crypto elapsed time is reported separately. These are cadence controls,
not physical ESP throughput or a hard 2 ms curve bound. Random work means the
number of assertions and Ready outcomes can vary; pass conditions concern
protocol invariants and definite terminal states.

Configure with CMake/Ninja, OpenSSL and SQLite. Supply
`TRAIL_MATE_MBEDTLS_INCLUDE` for the actual-header parser target. `abi.py` takes
toolchain, Crypto and SDK paths as arguments; machine-specific installations are
not encoded in the test. Use ASan/UBSan and active assertions for native targets.

Integrated acceptance accounts for fixed storage, shared NVS caches, temporary
allocations and task stack separately from common F02/PN ownership. The original
8192-byte estimate was a planning target, not an acceptance threshold or a reason
to reduce the 32-entry PR replay guard, 16-entry cost cache or four job slots.
Record actual compiler/runtime scope and remaining uncertainty with the results.
No firmware, device, remote binary build, publication or
pressure/OOM driver is part of this scenario. The licensing publication hold
remains active.

The existing `network_stamp_actual_esp` executable also accepts
`--f02 <frames.json>` for the current ordinary sender controls. This mode links
the concrete `EspNvsLxmfTickets` provider and real software SHA256, reusing the
private-provider scenario's explicit NVS/FreeRTOS ports. It executes the actual
sender binding, prepare/poll/cancel, ticket observer, late guards and Ready-tail
helper bodies. Its controls cover ticket-first selection, ordinary quota Full
and Busy retention, payload/metadata release, full destination lookup despite a
NodeID collision, current-ratchet encryption, and custom/GROUP boundaries.
Required or unknown-format network extensions with an evicted cost stay Pending
for rediscovery; legacy application data uses the codec's original marker rule.
Provider servicing is an explicit fixture step, not a storage-task acceptance.
PN stamping and resource I/O remain excluded collaborators and fail loudly if
entered. The fixture class is not the production object layout.

`reference.py --f02-frames <frames.json> --output <result.json>` checks the
captured plain announce and ordinary opportunistic ciphertext with pinned
RNS 1.6.0/LXMF 1.3.0. It verifies announce acceptance, ratchet decryption, LXMF
signature/content, and damaged-input rejection. Captured private material belongs
only to generated fixture ratchets. These wire checks do not reproduce a
specific third-party application report, transport or device configuration.
The original ESP/Linux reference-driver mode remains separate.

## Source-only publication profile

This source branch retains the previously public call implementation and does
not publish the later LXST call-integration changes. Configure with
`TRAIL_MATE_RNS_SOURCE_ONLY=ON` (the default here) and run
`network_stamp_actual_esp --rns-source <frames.json>`. Pass `--rns-source` to
the ordinary ESP/Linux oracle and the root reference-suite runner as well.
The result explicitly records that call integration is excluded.

This profile retains the ANN, PR, non-call LR, key cancellation/erasure and
ordinary delivery controls. Key erasure runs against an actual pending Delivery
preparation. The two later call-preparation scenarios, the corresponding call
LR oracle and the call-dependent lifecycle fixture are excluded. The Linux Link
target likewise retains its RNS checks and excludes its call-preparation block.
These exclusions do not establish call compatibility or repeat the separate
local call acceptance. The original full-profile controls remain in the test
sources for the separately retained combined implementation.
