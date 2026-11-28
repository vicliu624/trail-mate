# PN server custody integration probe

This standalone normal-correctness target exercises the released ESP PN receive
and recipient-serving paths. It compiles the actual core planner, file custody
provider, SdRecordFileIo, Link/resource runtime, inbox ChatService/SQLite, and
production adapter method bodies extracted without control-flow substitutions.
It does not build an application or firmware and is not an allocation-pressure
driver.

The host environment supplies deterministic identity/time, a carrier frame
capture, POSIX FILE/fsync implementations of the SD runtime, and a fixed software
SHA implementation behind the host mbedtls storage-hash API. Production PN jobs
use the shared software postage backend directly. The actual production
destination-aspect derivation is extracted; recipient scope is not an identity
memcpy approximation. The response sink captures the bytes passed to the
transport response API after the real authenticated request planner.

The generator reconciles duplicate declarations introduced when the older inbox
fixture consumes the newer peer fixture. Duplicated production receipt bodies
must match exactly before one copy is omitted. The new server handlers, pumps,
and client forwards are extracted verbatim and hashed. No hand-written
replacement accepts a batch, marks a Resource complete, or authorizes a proof.

From a stable source checkout on Linux:

    cmake -S tests/rns_lxmf_interop/pn_server_custody -B .codex-build/rns-acceptance/pn-server-custody/build -G Ninja
    cmake --build .codex-build/rns-acceptance/pn-server-custody/build --target pn_server_custody -j 4

For a shared Windows checkout, freeze.py REPO makes a content-verified source
copy under this target's dedicated cache. Configure the target from that copy.
Only this target may write its cache; other targets use independent caches.
run.py build REPO captures raw native build output. run.py run REPO executes
the remote, local, cold-seed and cold-replay modes against fresh isolated state
directories keyed by the ELF hash, preserving raw stdout/stderr and exit codes.
The driver never overwrites an existing test state.

The normal cases cover pending packet proofs, canonical ciphertext duplicates,
write/sync failure, retained committed prefixes, media retirement during put,
proof-send failure followed by real Link slot reuse, Resource admission/part
reception and cleanup, recipient-scoped GET/haves, local typed durable acceptance,
and cold-process inbox deduplication. A separate actual-store wrapper retires the
lease immediately after confirmed Duplicate to check the core post-write gate.
A handled envelope with no typed receipt precedes valid local text to detect
local-drain starvation.

The test invokes the production bounded pumps explicitly. Runtime scheduling is
reviewed at their processRuntime call sites; it is not a full firmware timing
measurement. Resource diagnostics emitted by the explicit host serial port are
retained in raw stderr and distinguished from sanitizer failures. The non-ESP
split-resource server path is outside this target. A successful component or
compile result is not whole-server acceptance; use the final process receipts
and their exact source/ELF hashes to determine which cases passed.

The separate `pn_upload_retry` target covers the ordinary outgoing PN outer32
retry boundary. Select it with `cmake --build BUILD --target pn_upload_retry`,
then run `BUILD/pn_upload_retry`. It compiles the actual ESP PropagationClient
and incremental stamp implementation and extracts the unchanged production
`queueReadyPropagationUpload` body. Prepare/open Link availability and deferred
carrier capture are explicit host ports. The malloc port does not inject
allocation failures; the RNG port uses OpenSSL, and the mbedtls host API uses
the shared software SHA implementation. No server matrix is run by this target.

It checks Ready retention after actual queue/open failure, same-node recovery,
WaitingNode recovery, changed node, higher/lower announced cost, repeated
rebind, cancellation, expiry and corrupt canonical ownership. Six
`PN_RETRY_CAPTURE` stdout lines contain JSON records of the actual queued batch.
Collect those JSON objects into a fresh `captures.json` array, then run
`reference_upload_retry.py captures.json fixed` with the pinned reference
environment to invoke the actual official PN stamp validator. The `baseline`
argument expects the original five rebind failures and the unchanged same-node
case; retain that evidence before applying a production fix.

This small target uses an opaque destination/ciphertext container to test PN
postage ownership and the original transient domain. It does not claim
recipient decryption, signature acceptance, live network timing, physical ESP
memory peaks or whole G03 acceptance.

Two separately selected normal modes close the remaining incoming-owner
branches without rerunning the historical server matrix:

- `part_pending_replay`: retain the actual final Resource part, deliver it
  again while the matching custody owner is pending, and verify unchanged
  owner/payload/admission, no premature proof or write, then one durable
  completion and cleanup.
- `local_generation_late`: perform the old delivery's actual ChatService/SQLite
  transaction and retain its real typed callback in an explicit one-slot host
  port. Retire the old receipt through actual expiry and reserve a fresh local
  generation before forwarding the true canonical Persistent result. A labelled
  stale Rejected negative control before pumping cannot retract that durable
  fact. Only the current transport/generation may complete; no local wire proof
  or custody deletion occurs, and duplicate processing keeps one stored row.
  The historical first attempt's stricter attempt-isolation assertion invoked
  Persistent before a real transaction and remains a fixture-contract diagnostic.

Invoke each as `BUILD/pn_server_custody MODE ABSOLUTE_FRESH_STATE_ROOT` once.
Use the immutable released production snapshot and explicit fixture overlays
for source-bound evidence. These modes introduce no allocation-failure,
pressure, large-resource, positive multisegment or physical-device claim.
