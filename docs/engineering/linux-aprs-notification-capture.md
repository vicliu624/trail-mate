# Linux APRS raw notification capture

The Linux worker owns the internal `detail::Capture` component. BLE event
admission copies notification bytes into a fixed 64-slot ring, up to 512 bytes
per chunk. Admission performs no file IO. The existing per-boot JSONL schema
retains session, sequence, monotonic capture time, FFF3 characteristic and raw
hexadecimal bytes.

## Completion and loss accounting

Normal worker ticks write at most four queued chunks. Worker shutdown calls
`finish()` to exhaust the remaining admitted queue before publishing its final
snapshot. Every serialized record is flushed to the output stream. The exact
encoded byte count, including any existing append-file contents, enforces the
2 MiB per-file limit. Binary output keeps byte accounting consistent across
host tests and Linux.

If opening or writing the file fails, or an admitted chunk no longer fits the
byte budget, the component accounts for that admitted chunk as lost. Remaining
admitted chunks are retired with the same accounting and further admission is
rejected. The adapter already counts admission rejection; the runtime adds
post-admission capture losses to its `capture_drops` snapshot with uint32
saturation. Computing this from the adapter snapshot on each publication avoids
counting the same loss repeatedly.

Raw traces provide best-effort diagnostic evidence and explicit loss counters.
The durable settings/message journal continues to use its separate stable-store
commit contract.

## Cross-launch retention

Previously each application boot used a new `notifications-<decimal>.jsonl`
file with an 8 MiB file limit and no aggregate retention policy. The worker now
uses the existing Linux packet-log scale: a 2 MiB current file and at most one
eligible previous file, for at most 4 MiB of managed regular capture files once
retention completes. The previous eligible file with the newest modification
time is retained; filename order breaks ties. Legacy files larger than the
current per-file budget are retired. As before, filling the current file stops
capture for that runtime instance and reports losses; this is not continuous
in-place rotation. A subsequent application boot receives a new current path.

Retention starts only when a chunk is ready to be written. Construction and
`tryRecord()` perform no retention IO. Each ordinary `drain()` examines at most
16 directory entries, including unrelated names, and retains only one candidate
path rather than allocating a directory-sized vector. Records remain queued
while this initial sweep is pending. The existing 64-slot queue and rejection
accounting still apply. After a successful sweep, ordinary ticks continue to
write at most four records. `finish()` completes pending sweep slices and drains
the remaining admitted records before shutdown.

Only regular files with the exact numeric boot filename grammar are managed.
Settings, message journals, exported traces, directories and symlinks are left
alone; a symlink at the current managed filename is rejected rather than
appended through. A failed scan or removal stops this capture instance and
accounts for its queued chunks as lost. It does not create another file while
the existing directory cannot be brought within the policy. An existing current
file over the configured limit is rejected without appending or destroying it;
this failure is reported rather than qualifying the directory as within budget.
The policy assumes one runtime owns a state directory; probes must use their
own directory. It
does not bound unrelated user files, recover inaccessible legacy files, provide
power-loss durability, or preserve traces indefinitely.

## Regression evidence

The tests use the same header as the production runtime and real file streams.
Before the fix, shutdown retained 8 of 10 admitted records; file-open failure
accounted for 0 of 10 admitted records; the byte-budget scenario also failed.

After the fix, all applicable scenarios passed on the Windows host and the
ARM64 executables passed these six scenarios on Cardputer Zero:

| Scenario | Evidence |
| --- | --- |
| Shutdown backlog | All 10 admitted records retained in sequence, with copied bytes unchanged after the caller mutates its buffer. |
| Open failure | A missing parent directory produces 10 accounted losses and rejects further admission. |
| Write failure | Linux `/dev/full` produces accounted losses and rejects further admission. |
| File budget | Output remains within the configured byte limit; written records plus accounted losses equal admissions. |
| Maximum chunk | A 512-byte chunk and uint64 maximum metadata retain exact hex and numeric values with the correct file byte count. |
| Cross-launch retention | An 80-file history is processed in bounded slices, only the newest eligible previous capture is retained, and 20 simulated launches remain within the two-file aggregate budget. Unrelated files/directories and symlink targets are unchanged; an oversized current file is rejected and preserved. |

The portable test project is `tests/aprs_notification_capture`. The `/dev/full`
scenario is registered only for Linux. The Linux runtime suite and the complete
ARM64 application also rebuilt successfully after extraction and integration.
This change does not enable an ESP backend or change RF framing.

The latest ARM64 run also passes four private GIO integration cases against the
production runtime/adapter/core/store: ordinary receive, combined connection and
service-owner recovery, suspend/resume, and a pending simulated transmission with
late local receipts. Each case requires raw recorded chunks to equal the emitted
notification bytes exactly. New-message notification deduplication and existing
loss invariants pass. `aprs-capture-retention-evidence.json` records all ten native
cases and executable/source hashes. These cases use an owned private D-Bus peer,
not real HCI or RF. The installed application and its existing traces were not
updated or pruned by these tests.
