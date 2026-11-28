# Linux protocol and SQLite incoming acceptance

This increment joins the actual Linux announcement/Link/resource entry owners,
actual ChatService/ledger and actual LinuxSqliteChatStore. The incoming queue
and raw frame sender are explicit borrowed environment ports. They do not
generate a proof or decide persistence success. Official RNS/LXMF constructs,
encrypts and verifies the peer wire path.
Upstream Link registration, first-hop/physical metadata and watchdog/advertise
scheduling, plus the native test clock, are explicit environment ports. The
protocol, encryption, parsing and proof-validation bodies remain unchanged.

The fixture is designed to cover the protocol/business seam, including an already-persistent
pending proof after sender failure and SQLite rollback/deferred/restart cases.
It does not certify LinuxMeshWorker's commit command queue/incarnation, live
sockets or propagation `haves` custody deletion. Those need their actual worker
or propagation closure. The existing actual Linux Resource entry rejects split
advertisements; rejection is covered and positive split completion is not claimed.

The CMake target must be added after the parent's `linux_ratchet_runtime`
target. It reuses that one runtime with its transitive dependencies and emits
a linker map for a caller-specific source/object audit. It never creates a
second common runtime. Root wiring belongs to the integration owner. A failing
or stale G02 archive is not eligible for replay; wait for a current, terminal
archive handoff and validate this target's actual linked closure.

The reference driver requires the current runtime archive/manifest as well as
this fixture's generation manifest, binary paths, source revision and output.
All relevant C and C++ code must be ASan/UBSan instrumented. An archive manifest
must expose `archive_sha256`, `source_revision`, a repository-relative
`source_sha256` map and `eligible_for_replay: true`. That eligibility belongs
to a current terminal, source-bound archive handoff with verified sanitizer
scope, not a manually relabeled failing baseline;
the wrapper must not invent that binding from an old successful artifact.

The coordinated handoff additionally binds `source_revision` to a full Git
commit, `source_tree` to its `HEAD^{tree}` object hash, and `source_root` to the
actual frozen checkout's native Linux absolute path. `configure_exit` and
`build_exit` must be integer zero. The driver requires:

- `runtime_archive: {target: "linux_ratchet_runtime", path, sha256, bytes}`;
  its digest must equal the compatibility alias `archive_sha256`.
- `compile_commands: {path, sha256}` with both address and undefined-behavior
  sanitizers for the actual runtime and the selected probe's C/C++ entries.
- `executables.linux_incoming_worker` (or `.linux_incoming_durability` for the
  original seam): `{path, sha256, bytes, map: {path, sha256, bytes}}`.
- `artifacts: [{kind, path, sha256, bytes}]` covering actual object, link map,
  ABI probe object and generated symbol header provenance. The worker's map
  must contain the handed-off archive, real worker/protocol/store objects,
  and both compiler-derived wrapper symbols.

Paths are native Linux absolute paths. The Windows driver can map explicit
`/mnt/<drive>/...` paths to the same local files; artifacts elsewhere require
running the driver in that Linux environment. Both `--probe` and its local
file argument must identify the bound executable. The driver records the
original handoff hash, verified artifacts and sanitizer entry counts, then
checks artifact stability again after replay. These guards do not replace
the primary's build/source/object audit or turn a source-only handoff eligible.

The state directory is caller-owned test data and is retained for the named
restart comparison. QUIT/EOF closes identity and SQLite owners before the next
process opens the same state. Tests do not remove a user's application state.

The original borrowed-inbox fixture passed syntax/format checks only. No native
durability or official-peer success is claimed until the parent supplies the
new runtime archive/manifest, builds this target and executes the driver.

## Opt-in actual worker companion (unexecuted source)

`TRAIL_MATE_INCOMING_WORKER_TESTS=ON` adds `linux_incoming_worker`. The default
is OFF. It links the same `linux_ratchet_runtime`; it never compiles a second
common runtime. Configuration of this opt-in target compiles one ABI symbol
probe with the same compiler/includes. Do not configure it before the primary
owner releases the shared fresh-runtime build window.

The companion binds a temporary TCP port strictly on `127.0.0.1`. Its worker
uses an unavailable radio and `allow_physical_radio=false`. Official peer bytes
cross HDLC and the real curl TCP/network/Links owners, real worker incoming
polling, ChatService, SQLite, the worker's real incoming commit queue, and
eventual forwarding to the original protocol owners. The polling adapter
returns the actual worker commit port and owns no substitute acceptance queue.

Two compiler-derived `--wrap` symbols are exclusive to this test executable:

- `LinuxReticulumLinks::commitIncoming`: forwards every argument to the real
  function, observes dequeue tokens, and optionally pauses at that call boundary
  outside the worker mutex. The worker calls its radio owner before its network
  owner; only the former is counted as queue consumption. The sender port can
  fail the initial proof send and checks the actual SQLite hash before a proof.
- `LinuxReticulumNetwork::tick`: calls the real tick first, then copies its real
  snapshot on the owning worker thread. The command thread reads synchronized
  copies rather than inspecting production state across threads or guessing
  progress from a fixed sleep.

The trace mutex is never held while the command thread calls a production
worker API. The commit latch has a bounded failure path and is released before
shutdown, including EOF/error cleanup. No private-memory access, copied worker
queue, replacement Link, or injected persistence success is used.

Invoke the existing reference driver with `--worker` and the worker executable
as `--probe`/`--probe-local-file`. All original fresh manifest, archive, source,
sanitizer and before/after stability requirements still apply. The source adds
actual worker rollback/deferred recovery, single-Resource failure/completion,
initial proof failure/real retry,
cold restart/duplicate, bounded queue and receive-configuration cases. The
original borrowed-inbox matrix remains separately selectable without `--worker`.

Receive-configuration coverage includes a real authenticated message whose
SQLite transaction has completed while its durable callback is still queued.
The actual configuration API clears that callback. The test then establishes a
new production TCP connection and Link on the same worker, retransmits the
original envelope, and checks its persistent duplicate proof without another
message row or unread increment. This differs from the UNKNOWN-token clearing
control and the separate cold-process restart cases.

The 32/33 queue controls deliberately use UNKNOWN full tokens while the real
consumer is paused. They establish metadata queue behavior only; they are not
32 authenticated packets or 32 durable deliveries. A refused commit cannot be
assumed to reenter the queue on same-Link retransmission: the actual Link's
pending duplicate path may retain it without another business callback. Any
such recovery gap must be reported to the production owner, never hidden by a
test-only replay hook. Reset coverage concerns actual queue clearing and a
fresh retry after restart, not an invented epoch field on public tokens.

This companion has not been compiled, linked or replayed. These are planned
assertions, with no new worker/native/official-peer PASS claimed. It excludes
physical RF, hardware power cuts, PN custody deletion, positive split-resource
completion and allocation-pressure/OOM acceptance.
