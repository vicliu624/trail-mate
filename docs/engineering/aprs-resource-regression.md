# APRS resource regression

This audit is in progress. APRS remains Linux-only. Passing a Linux build or
the ESP stack guard does not qualify the feature for an ESP target.

## Existing implementation references

- `modules/ui_shared/src/ui/screens/agenda/agenda_page_components.cpp` sizes
  pages to the viewport and resumes pagination after the last rendered row.
- `modules/core_mesh` protocol services own reusable packet and event scratch
  storage rather than placing large protocol objects on task stacks.
- `modules/ui_shared/src/ui/runtime/memory_profile.cpp` defines shared font,
  supplementary font and map cache limits. New localized pages must use the
  existing localization and font routing under those limits.
- `docs/protocol_runtime_budget_policy.md` describes bounded work
  and coalesced background processing.

## Confirmed changes

The contact-actions and node-info pages no longer allocate arrays of 256
contacts or positions on the stack. They search through the existing paged
service interface with one record of output storage. Conversation rendering
also reads through one message record instead of a 64-record automatic array.
The Linux message query filters directly into the caller's output buffer;
it no longer allocates and copies an entire matching conversation per query.
Output ordering, total count, capacity limits and `has_more` are retained.

Navigation ignores a request for the current page and unwinds descendants
when returning to an existing ancestor. Menu cycles therefore do not append
duplicate routes indefinitely. Returning to an ancestor restores its saved
control focus. Node-info age formatting occurs when the displayed elapsed
second changes, instead of on every 100 ms timer callback. Existing radio
status refresh similarly formats only changed values.

Conversation widgets are now limited to a viewport-sized page derived from
the available body height and the active body/caption font line heights. The
shared bottom-bar Menu provides Older messages, Newer messages, Latest messages
and APRS settings. Older retained messages are no longer cut off at 64 rows.
Historical page endpoints remain pinned when the total grows; Latest follows
the tail. A pure paging test covers 130 records, growth while reading history,
empty data, capacity normalization and endpoint clamping. Message events are
coalesced into a pending redraw and deferred while a menu or editor is open.

The Linux worker now checks the existing model revision before reading or
copying the message, contact and position projections. It checks the settings
revision before copying settings. Link state and counters still publish every
worker iteration. Initial projections are always loaded, including an empty
revision-zero model. A failed model read preserves the previous published
vectors and revision, reports the error and retries on a subsequent iteration.
Settings scratch is worker-owned rather than an automatic protocol/config object.

The runtime test build has compile-time-only projection counters. Tests require
the worker tick count to advance while model/settings publication counts remain
unchanged at idle, a settings commit to refresh settings without refreshing the
model, a contact commit to refresh the model, and a revision conflict to refresh
neither. The counters and getter are excluded from production builds; the test
compile definition is present in the host test project and absent from the
ARM64 application build rules.

Core service startup now queries the journal's message/contact counts and reads
directly into its final `inbox` and `people` containers. Each is sized to the
actual available count, capped at the existing 256-record service limit. Empty
journals do not create 256 placeholder records. The previous two automatic
256-record arrays and automatic settings copy are removed; no replacement
permanent scratch arrays are added. `IJournal::sizes` is implemented by the
production file store and the test journal. Recent-message ordering is explicitly
defined as the newest retained records in journal order. Failed recovery writes
restore the affected in-memory message state before returning the error.

Startup tests cover empty, three-message and 300-message journals, exact read
capacities, newest-256 retention, count-query failure, store readiness/counts,
and the existing durable restart-state transitions. Core, file-store and Linux
runtime suites pass, as do ARM64 application, fixture and probe builds. A
compile-only ARM64 Clang 19 `-O2 -fstack-usage` run reports a 384-byte static
frame for `Service::initialize` (source SHA-256
`933a177b63e3224971ce5adda11edec8ba6c0c8190177ddc9435bcfbe97f7387`).
This is the function's own frame, excluding callees, allocator work and interrupt
context; it is not an ESP32 measurement or total task stack budget.
The subsequent four-case private GIO regression also passed against the rebuilt
probe: `aprs-startup-storage-gio-evidence.json` records receive, recovery,
suspend/resume and pending simulated TX results. No real controller or RF was
used for this storage regression.

An ESP32-S3 compile-only size probe measured the removed contact array at
28,672 bytes, position array at 51,200 bytes, and message array at 13,312 bytes.
These measurements describe object storage, not a complete stack or heap
budget. The probe was not linked into or uploaded as firmware.

## Verification on December 2, 2026

- ARM64 Wayland, fbdev and screenshot capture builds completed successfully.
- The received-summary test passed.
- The host runtime suite passed, including new persisted message paging cases
  for interleaved conversations, one-record pages, out-of-range offsets,
  caller capacity, invalid output and `has_more`.
- `python -X utf8 scripts/check_esp_stack_hygiene.py` passed. This guard has
  narrower coverage than the full resource audit.
- Native Cardputer Zero capture action `aprs-navigation-cycles` passed 100
  child/Menu cycles, ancestor focus restoration, repeated Menu on the root,
  and root Back closure. It used private fixture storage with radio and RF
  transmission disabled; installed application data was not changed.

Native capture SHA-256:
`900cae25e8483f8b0d2fc70446b4e825052d32b413371e2af45c38e0334a19da`.
The private run log is
`/home/pi/trailmate-aprs-integration/resource-native-1/navigation.log`.

A subsequent native paging run used 70 labeled messages with radio and RF TX
disabled. All 70 were reached without duplicate rows. The maximum simultaneously
created message rows was one for the Cardputer Zero profile. Older, Newer,
Latest and keyboard Menu operations passed. The tested capture SHA-256 was
`2e69f80d7e9a466acc203d013d0c5a34ec919f170e42355f212aa9fe0c6b05c8`;
the run log is
`/home/pi/trailmate-aprs-integration/message-pages-native-1/capture.log`.
The resulting screen is
`docs/images/cardputerzero/aprs-production/aprs-message-page.png`.
The endpoint test does not qualify concurrent journal retention/eviction during
history browsing; that boundary still needs regression coverage.

The revision-gated worker change passed the host runtime suite, ARM64 app and
probe builds, and four private GIO cases: receive, combined connect/service-owner
recovery, suspend/resume, and pending simulated TX with late local receipts.
Each case checks the production adapter/runtime/core/store path, raw notification
recording and message-notification deduplication. The runner exit code is zero;
see `aprs-projection-gio-regression-evidence.json`. These tests do not use a real
controller or RF and do not replace the outstanding physical radio acceptance.

## Translation table storage

The shared locale table audit now uses the real LVGL line reader and GNU ARM32
allocation instrumentation against all thirteen current TSVs and the original
943-key Simplified Chinese table. The legacy parser snapshot and current loader
produce identical row counts and content checksums for every input. The new
loader counts usable rows, reserves their final capacity, decodes string views
and clears/releases partial tables on read failure or row-count changes. Catalog
registration now performs only streaming validation/counting; only activation
allocates the full table. Existing inactive-locale release remains in place.

For the current 1,330-key Simplified Chinese table, retained C++ allocation
payload falls from 127,757 B to 93,293 B and peak from 171,979 B to 93,534 B.
The original 943-key table used 71,747 B with the legacy parser, so expanded
translations still add 21,546 B of active-table payload after this improvement.
Current Arabic falls from 147,114 B retained / 185,885 B peak to 112,650 B /
112,891 B. Catalog-only probing retains no table payload and peaks at 362 B of
tracked C++ allocations for these cases. Allocator headers, C/libc/LVGL
allocations, IO buffers and task stacks are outside this measurement.

Functional tests cover empty/invalid rows, sorting, Unicode/escape behavior,
read errors, file growth/shrinkage and shrinking a reused container. ARM64 app
builds and the ESP Pager build pass; APRS remains excluded from the ESP build.
The native English/Chinese page, focus, content and ownership roundtrip passes
against the updated parser. `locale-table-memory-evidence.json` contains all
per-language results and source hashes. These results do not qualify the total
heap on an actual ESP device or every language-switch failure path.

## Contacts card storage and locale routing

The APRS Contacts card no longer allocates 256 position records in
`refresh_node_card_ui`. It queries the existing paged service into one
page-owned position record. A compile-only current Xtensa probe confirms the
removed array was 51,200 B. The full 1,824 B settings output is now lazy,
page-owned scratch rather than an automatic config object; Contacts cleanup
already destroys/reconstructs its state and releases this owner. These fields
exist only under the Linux APRS feature guard. Map refresh similarly keeps its
settings output in its heap-owned layer instance. Bulk map projection workspaces
were subsequently reduced and given an active-layer lifetime as described below.

Native card regression passes all eight English/Chinese age/distance combinations,
then four age-enabled cases with a 2,200 ms wait covering the 2,000 ms Contacts
refresh interval. Age text changes in place without losing focus. The existing
card structure and 24px symbol remain, user names stay Content text, and UI
provenance/age/distance/unknown-position text uses the shared locale/font route.
Shared age formatting handles epoch-qualified Contacts and monotonic Node info
separately, including future/unknown and 90-day epoch samples. No translation keys
or private language tables were added. Map marker tests and the ESP Pager build
pass with APRS still disabled on ESP. See `aprs-contact-locale-evidence.json`.
These fixtures have no valid remote station position or local GNSS fix, so the
known-coordinate/distance branch still needs separate projection-path coverage.

## Map projection ownership and bounded reads

The existing shared `MapMarkerCache` limits itself to 32 markers and checks a
2,816-byte structure ceiling; overlay paths also stream directly from their
existing snapshot. These are the reference patterns for the APRS audit. APRS
must retain its own entity/source data for Node info, so this change does not
claim its allocations match that existing marker-cache budget.

The APRS layer no longer mirrors 256 complete contacts and 256 complete positions.
It reads pages of at most 16 records, retains only ignored station identities,
and projects at most 32 visible records plus the overflow indicator. Reads remain
bounded by the service's existing 256-record limit. Contact and position page
revisions must agree; failed reads or a changing revision hide the incomplete
projection and retry on the next tick, rather than bypassing the ignore filter.
Stable successful refreshes retain button identity and press/click ownership.

The marker storage and projection workspace are allocated only when the APRS
map layer is enabled. Disabling it deletes its marker widgets, evicts their
image descriptors and releases both C++ allocations; enabling it constructs
fresh bindings. Page destruction releases them too, including when the parent
has already deleted its LVGL objects. The base layer still owns its settings,
timer and empty root/overflow widgets. The timer remains necessary to observe
settings changes; disabled ticks do not query contact or position pages.

An AArch64 GNU-target Clang record-layout probe reports 20,608 bytes for the new
workspace versus 92,928 bytes for the previous inline scratch arrays, a reduction
of 72,320 bytes. The current base implementation is 1,880 bytes and its 32 marker
records occupy 8,960 bytes. Native allocation instrumentation tracks ordinary
C++ `new` payload and verifies 25 enable/disable cycles without accumulation,
idle refresh stability, and full release at destruction. These figures exclude
LVGL/C allocations, allocator headers, image-cache payload and stack/callee use;
they are not total process memory or an ESP heap qualification.

The native map regression also checks late-page ignored contacts and positions,
revision changes, contact read failure and recovery, disabled read suppression,
parent-first destruction, category/destination filters, bounds, stable focus and
press-to-click entity ownership. APRS remains Linux-only.

The test passes on both the Windows host and Cardputer Zero ARM64. The latter
reports 1,880 B of tracked ordinary C++ allocation payload while disabled and
31,448 B while enabled; each disable releases 29,568 B and destruction returns
to the pre-layer baseline. All 25 cycles and parent-first destruction pass.
Wayland, fbdev and capture application builds also finish with exit code zero.
`aprs-map-resource-evidence.json` records the native executable/log/source hashes
and these limits. The installed application was not updated for this regression.

The shared localization fallback test also checks that a failed font activation
releases its translation table before falling back to English, then recovers to
Chinese. Its separate evidence is `locale-resource-fallback-evidence.json`; the
private fault fixtures do not alter installed resources or real locale statuses.

## Runtime projection buffers

The published UI snapshot remains separate from the single-owner core/store.
The intermediate message/contact/position storage no longer consists of three
permanent 256-record arrays. Worker-owned vectors grow for the actual record
count under the same 256-record ceiling; growth releases disposable staging
storage before allocating its replacement. Completed reads swap all three
buffers into the published snapshot under the existing mutex. Prior public
buffers become reusable staging, avoiding record copies on publication and
new record allocations during steady updates. When a published vector becomes
empty, its previous buffer is released in that same publication, even if the
empty model never changes again.

Contact/position counts and revisions must agree between metadata and record
reads. Journal reads retain newest-record ordering. Metadata/read failure,
changed counts/revisions and allocation failure return an error without
publishing a partial candidate; the previous public snapshot remains usable.
Reporting notifications use the same count-sized contact reader and existing
worker-owned settings scratch, removing their automatic settings object.
Record allocation/release is on the worker, outside BLE notification admission.

The GNU AArch64 Clang layout probe reports `LinuxAprsRuntime::Impl` at
202,160 B before and 69,120 B after, removing 133,040 B of fixed instance
storage. This excludes all separately allocated objects and record buffers.
The staging metadata itself is 80 B on AArch64. Published and staging record
copies still exist when populated, each bounded by the original record count;
this is not a claim that full-capacity snapshots have disappeared.

Clang 19 `-O2 -fstack-usage` reports the report/event method's own static frame
at 1,952 B before and 144 B after, and publication at 368 B before / 336 B after.
The new projection reader has a 192 B own frame. These exclude callees,
interrupts, allocator work and total task stack; they do not qualify an ESP port.

The helper regression covers empty/three-record/300-record inputs, newest-256
ordering, ten injected read/count/revision failures, failed record allocation,
successful recovery, stable double-buffer reuse and immediate empty release.
One hundred warm refreshes add no ordinary C++ allocations. Runtime assertions
also require zero record-capacity bytes for an initially empty worker and one
record per side after warming a one-contact model. Test-only capacity counters
remain excluded from production builds. The Windows fault injector targets
record allocations because its Debug STL allocates iterator proxies inside
`vector`'s noexcept default constructor; failing that proxy tested the toolchain
termination path, not production record allocation recovery.

All seven native ARM64 cases pass on Cardputer Zero: the model helper and
runtime suites, four production-path private GIO receive/recovery/suspend/pending
TX cases, and the production report-notification UI. Raw notification chunks
still match the emitted bytes exactly. The native helper reports 80 B metadata,
zero empty record-buffer bytes, and 3,120 B combined capacity payload for two
buffers each holding three messages, contacts and positions. Its 100 warm
refreshes allocate no new ordinary C++ blocks. Immediate empty release and
failed-candidate isolation are required by the test.

`aprs-model-buffer-evidence.json` records the latest executable/source hashes,
native case receipts, compiler layouts and own-frame stack measurements. The
native report popup in `aprs-model-buffer-map.png` under the production screenshot
directory was inspected after capture. Host tests, ARM64 app/probe builds and the
ESP stack guard pass. Physical keyboard/LCD, real HCI/RF, total process memory,
long-term endurance and ESP heap qualification remain outside these tests. No
installed package or installed application data was changed.

## Core model reservation and adapter ownership

The earlier initialization audit removed automatic restore arrays, but a separate
constructor audit found that core `inbox`, `people` and `positions` still reserved
256 records each before journal counts were known. Those three reservations are
now removed. Initialization retains its count-sized reads, and subsequent
insertions use a shared private helper that grows capacity under the same
256-record ceiling. At capacity it retains the existing oldest-record eviction
order. This also prevents an arbitrary restored count, such as 193, from causing
an implicit vector growth beyond 256. A failed record allocation leaves existing
records intact and reports `NoCapacity`; it does not escape the worker as an
uncaught record-reserve failure. Durable journal commits keep their own success
contract, including when the best-effort in-memory cache cannot grow.

The baseline and updated empty-core allocation probes use the same source test,
native GNU AArch64 toolchain and allocation instrumentation. They track ordinary
C++ allocation payload, not allocator headers, libc or total process memory.
The baseline guard is expected to fail because it detects three full-record
allocations; that expected failure is recorded separately from the passing
updated implementation. Existing core behavior tests cover message/ACK/restart
state, report projection and settings. The bounded-container test exercises 600
arrivals, newest-256 order, no new allocations at full capacity, arbitrary restored
counts, initial/growth allocation failures and recovery.

The K10 adapter's eight owned 128-byte RX slots and fixed event/receipt rings
remain appropriate for the documented borrow/release contract. RX admission
reserves event space for control progress; pool exhaustion drops/counts arrivals
rather than blocking. Stopping or reconnecting does not invalidate a frame still
held by a consumer, and releasing it retires that handle. The existing adapter
tests explicitly cover ownership across reconnect, saturation at eight frames,
loss counts and stale-session behavior. This audit does not shrink those rings
or claim all remaining automatic protocol/frame objects have been removed.

On Cardputer Zero, the empty core's tracked C++ allocation payload falls from
147,624 B constructed/initialized to 14,504 B constructed/initialized, a
133,120 B reduction. The baseline makes three full-record allocation requests;
the updated implementation makes none. Both release their tracked allocations
at destruction. These figures are separate from the earlier runtime instance
layout measurement and do not represent total application RAM.

The ARM64 core suite, memory guard and retained-record tests pass. Four private
GIO production-path cases also pass with exact raw notification equality:
receive, combined failed-connect/service-owner recovery, suspend/resume and
pending simulated transmission with late receipts. The baseline memory guard
returns its expected failure code, proving the regression check detects the old
reservations. Adapter ownership/saturation and discovery-budget tests pass on
both the Windows host and Cardputer Zero. An initially missing host discovery
test executable was built before accepting that suite's result.
`aprs-core-retention-evidence.json` records the baseline/current hashes,
allocation measurements, native cases and adapter checks. ARM64 app/probe
builds, host core/runtime suites and the ESP stack guard also pass. No real HCI,
RF, installed application or installed user data was changed.

## Query projections

The core message query now filters directly into caller-owned page output,
matching the previously corrected Linux message query. It no longer allocates
an intermediate vector of every matching message before selecting a page.
Total count, revision, offset, limit, capacity and `has_more` keep their existing
semantics, including zero-output metadata queries and out-of-range offsets.

Core and Linux conversation queries previously allocated a vector of complete
conversation records sized for every retained message, rebuilt it and sorted
it on each query. They now use an owner-held lazy `ConversationIndex` containing
only a latest-message index and unread count per conversation, capped at 256.
The index is rebuilt when the model revision or backing record storage changes;
unchanged queries copy only the requested rows. Sorting still uses each
conversation's greatest local message ID, so the source need not be ordered.
Both local and peer identities, SSIDs and group addresses remain distinct.
Titles retain their raw identity text and existing UI font/localization route.

An empty model does not allocate an index and releases a previously used one.
Allocation failure returns `NoCapacity`, and oversized source models are
rejected rather than growing beyond the retained-record ceiling. Each owner
adds one pointer to its implementation; the optional index is a bounded heap
object, not an automatic array of full protocol records. Earlier instance and
empty-core measurements are checkpoints before this additional pointer.

The old full-record projection remains only as an explicitly test-only fixture
for differential checks; production references were removed. The differential
test compares 60 mixed datasets and page/limit/capacity combinations, including
shuffled storage, unread/latest changes, local/peer SSIDs, groups, allocation
failure, large offsets and empty release. Core and Linux runtime tests also
exercise actual interleaved message/conversation pages and mark-read revision
changes. The core allocation probe has a loaded-journal mode that repeats the
actual message and conversation interfaces, rather than measuring only the
helper. These checks do not increase the 256-record policy or enable ESP APRS.

On Cardputer Zero GNU AArch64, the 256-record legacy projection peaks at
77,824 B of tracked ordinary C++ allocation payload and allocates 100 times for
100 queries. The current index retains 1,064 B and 1,000 warm queries add no
allocations; an empty model releases it. The actual core interface test runs
1,000 message queries and 1,000 conversation queries after index warmup with
zero additional ordinary C++ allocations. Both owners add one pointer; the
current empty core probe consequently reports 14,512 B rather than the earlier
14,504 B checkpoint. These figures exclude allocator headers, C/libc/LVGL,
other runtime objects and total process RAM.

The native boundary fixture also requires all 256 conversations to be distinct;
the earlier mixed fixture merged some group records and did not fill every
entry. Same-revision replacement storage and changed-revision unread updates
are covered. Core/runtime suites, four private GIO receive/recovery/suspend/
pending-TX cases and native 70-message pagination all pass. Pagination reaches
every record with at most one live message row and retains the existing Back/
Menu layout. An old on-device seed executable rejected `--message-fixture`;
the nine already completed cases were preserved and the UI case was rerun with
the current fixture in a fresh private directory. The native screenshot
`aprs-query-message-page.png` was inspected. `aprs-query-memory-evidence.json`
records the final binary/source hashes, measurements and ten native cases.
No installed application/data, real HCI/RF or ESP enablement changed.

## Raw notification history

The initial per-boot 8 MiB file bound did not bound history across application
launches. Capture now follows the existing Linux packet-log scale: a 2 MiB
current file plus at most one eligible previous regular capture, at most 4 MiB
after successful retention. The sweep is lazy, owns one candidate path, and
examines at most 16 directory entries per ordinary worker tick. No directory
listing or disk IO runs from notification admission. A failed sweep stops
capture with explicit queued-loss accounting; other APRS operations continue.
Exact numeric capture filenames are managed; settings, exported traces,
directories and symlinks are excluded. The current file still stops at its byte
limit rather than rotating continuously within a running instance.

The portable tests cover 80 legacy files, an oversized newest file, lazy
admission, bounded sweep progress, newest eligible history, unrelated files,
20 simulated application launches, aggregate bytes and loss accounting. Linux
also checks current/legacy symlinks. The original shutdown, IO failure, byte
limit and maximum-chunk tests remain applicable. See
`linux-aprs-notification-capture.md` for policy and failure limits.

All six capture scenarios pass on Cardputer Zero ARM64, including the existing
oversized-current rejection/preservation case. Four production-path private GIO
cases also pass with exact raw chunk equality: receive, combined connection and
service-owner recovery, suspend/resume, and pending simulated TX with late local
receipts. Host capture/runtime tests and ARM64 app/probe builds pass.
`aprs-capture-retention-evidence.json` records binary/source hashes and ten native
cases. No real controller/RF, installed package or installed trace is changed.

## Remaining acceptance work

- Audit the remaining model duplication, event drain budgets and inactive-page
  work against existing
  protocol service patterns.
- Continue the core/adapter hot-path ownership audit before considering an ESP
  port. The Linux-only feature boundary remains necessary; the existing ESP
  stack guard does not cover every newly introduced APRS path.
- Complete localization of dynamic summaries, notices, titles, symbol names
  and shared APRS contact UI. The source audit now covers the new module's
  translation calls, local UI factories and generated settings catalog; its
  currently inventoried keys pass. Native English/Chinese page/card switching
  and missing-resource fallback pass; validate remaining runtime paths and
  review-language glyphs under the existing font limits.
- Native private BlueZ UI tests now pass for backend unavailable and completed
  empty scans, including terminal text and retry focus; see
  `aprs-scan-lifecycle-evidence.json`. No real HCI/RF is used. Physical discovery,
  connection and radio acceptance remain separate, and no new deployment or
  ESP enablement is qualified by this audit.
