# Incoming receipt durability

Issue: [G03 / #132](https://github.com/vicliu624/trail-mate/issues/132).

These isolated targets extract complete production ESP direct, ordinary Link,
single-resource and PN download receive, envelope acceptance, typed commit,
receipt pump and standard proof/request methods without changing their bodies.
They reuse independently owned `esp_peer_interop` declarations and source lists
read-only, with standalone and existing-parent CMake support. Generated
declarations extend explicit environment ports; unrelated handlers throw.

The business forwarding port connects the actual incoming queue and commit
method to actual `ChatService`, `ChatMessageLedger`, `LinuxSqliteChatStore` and
`RamStore`.
SQLite triggers inject independent message and dedup insert failures. The actual
store must roll back both records before it reports failure. Deferred capacity,
recovery, duplicate and process-restart controls query the real database.

The Python oracle uses pinned official RNS/LXMF signatures, encryption, packet
packing and `PacketReceipt` proof validation. Direct traffic uses an explicit
non-ratcheted destination. Link traffic uses an explicit established-session
key, not a mocked proof; this target makes no handshake, socket, RF or device
claim. The full radio dispatcher is not compiled: the actual packet filter is
seeded before entry to verify its queue-rejection retry release. The official
Resource constructor separately demonstrates that `ResourcePrf` requires the
independent resource hash and expected proof, rather than the LXMF message hash.

The bounded `IncomingReceiptLedger` has separate native controls for reservation
before admission, full capacity without eviction, multiple packet attempts,
full-hash and callback-scope mismatches, failed proof retry, Link incarnation,
clock-wrap expiry, stale handles and volatile reset. Production direct, Link and
single-resource paths reserve an owner before queue admission and retain failed
proof sends for the mesh-task retry pump. Persistent storage must finish the
actual transaction; ordinary RAM acceptance is explicitly volatile.

PN custody is persistent-only. Its owner binds the original node/request and
actual Link incarnation; the tracker is reserved fallibly before queue admission.
ESP transient/haves publication reports allocation failure and retains eligible
owners. Consumed signature failures or fields-only handlers cannot authorize
deletion, and seen-only transients cannot become haves during listing. The actual
standard request sender preflights temporary storage and pending requests.
Official `LXMRouter.message_get_request` supplies encrypted responses and deletes
isolated test-node files only after a captured eligible get/haves Request.

| Target | Driver or scope |
| --- | --- |
| `esp_incoming_durability` | `../reference_incoming_durability.py` and `fault_reference.py`: direct/Link failure, recovery, capacity, collision, duplicate and restart |
| `esp_incoming_resource` | `resource_reference.py`: actual ESP resource completion, cull before callback, ResourcePrf and failures/retries; also supports direct/Link drivers |
| `esp_incoming_pn` | `pn_reference.py`: actual PN response/decrypt/queue/store/callback/pump/request and official node deletion |
| `incoming_receipt_ledger` | Bounded ownership controls |
| `incoming_acceptance` | Actual typed ChatService, SQLite/RAM, duplicate/deferred/rejected paths and protocol on retry |
| `state_controls/incoming_state_controls` | Seen-only listing, scoped tokens, stale cancellation, late rejection and persistent-only PN |

Configure `state_controls` separately into the matching `state-controls` build
subdirectory. `driver_lifecycle_test.py` checks real child-process cleanup.
G04 owns full malloc/new receive, post-commit and request allocation sweeps; a
no-fault run alone does not establish that acceptance.

Run from the repository root in the documented Windows/WSL environment:

```powershell
wsl -d Ubuntu-24.04 --exec cmake -S <repo-wsl>/tests/rns_lxmf_interop/incoming_durability -B <repo-wsl>/.codex-build/rns-acceptance/incoming-durability
wsl -d Ubuntu-24.04 --exec cmake --build <repo-wsl>/.codex-build/rns-acceptance/incoming-durability --target esp_incoming_durability esp_incoming_resource esp_incoming_pn incoming_receipt_ledger incoming_acceptance --parallel 4
wsl -d Ubuntu-24.04 --exec env ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 <repo-wsl>/.codex-build/rns-acceptance/incoming-durability/incoming_receipt_ledger
.codex-build/rns-acceptance/reference-current/Scripts/python.exe tests/rns_lxmf_interop/incoming_durability/pn_reference.py --probe <repo-wsl>/.codex-build/rns-acceptance/incoming-durability/esp_incoming_pn --probe-local-file .codex-build/rns-acceptance/incoming-durability/esp_incoming_pn --source-revision <exact-revision> --output .tmp/<job>/incoming_durability/pn.json
```

Replace `<repo-wsl>` with the absolute checkout path inside WSL. Baseline mode explicitly expects
the existing early-proof defect; a successful reproduction is not production
acceptance. Omit that switch only for a coordinated integrated implementation,
and review the resulting matrix against its policy. Never use an old binary to
claim current-source acceptance: generation and oracle reports bind source,
transitive headers, extracted fragments, generated declarations, driver and
binary hashes and check stability around each run. Every started native process
is awaited to its terminal exit. Earlier C++ UBSan / C ASan baseline reports are
historical evidence; the current targets enable ASan and UBSan for both languages.
Current ESP/Linux incoming split resources are rejected, so split controls are
negative only. Large outbound resource-based PN request completion and durable
PN server custody have separate owners/evidence. No physical power-loss or fresh
handshake claim is made.

No PlatformIO build, firmware upload, staging, commit, push or release is part of
this target. Root CMake, runner and acceptance status are owned by the integration
and independent verification tasks.
