# Persistent remote PN custody providers

This additive component supports G03 #132 and G04 #133. It is not wired to a
server adapter, configuration or proof path. Existing RAM `Stored` acceptance
does not acquire durable semantics merely because these providers exist.

`IPropagationCustodyStore` separates remote custody from local inbox/volatile
packet acceptance. Keys include the entire transient32 and destination16.
`payload_hash` is SHA-256 of the exact retained bytes, independent of how the
upper protocol strips network stamps to obtain its transient ID. Both backends
verify that hash and compare actual bytes before returning `Duplicate`.
File recovery re-establishes a successful session-bound writable sync after
validation, because readback alone may see a commit byte only in a cache after
an earlier failed sync. A failed recovery sync leaves the provider closed.

Only `Stored` and `Duplicate` permit the caller to conclude committed custody.
`Indeterminate` means a commit was attempted but confirmation failed. Do not
send a custody proof, delete prior data or issue a compensating delete; call
`recover`, then retry the same record. A retry can observe either an existing
exact durable record or a safely absent attempted record. All non-success
output counts are zero and caller buffers must be ignored. Upper-layer server
admission, authentication, transport/resource proofs and PN `haves` handling
remain separately owned and unintegrated.

The owner must serialize operations, including across processes, prepare
distinct canonical paths/directories and prevent backend mutation by other
owners. A paged listing must not overlap mutations; restart its cursor after
mutation. Listing, reads and explicit deletion are recipient-scoped. The
provider does not authenticate a remote peer: `eraseAuthorized` is the caller's
contract to invoke it only for already authenticated recipient `haves`.

## Bounds and backends

The common limits allow at most 32 records, a retained payload of at most
65,536 bytes and a separate aggregate retained-byte quota. New records are
rejected at quota; existing custody is never evicted to make space. The wire
resource and whole-batch F08 limits remain upstream responsibilities; this
65,536-byte storage limit does not add 96 bytes to their admission budget.

The ESP-compatible `PropagationCustodyFileStore` uses the existing
`RecordFileIo` transport and borrowed `SnapshotStreamHash`. Production SD
composition supplies a session-bound `SdRecordFileIo` or
`SdBorrowedRecordFileIo` and a caller-owned `SnapshotStreamSha256`. The actual
sync chain reaches `SdRuntimeFile::flush()` and `FsFile::sync()` under the
existing durable-commit bus lock. It rejects unavailable/non-SdFat media,
replacement sessions and external block ownership rather than falling back
to internal flash. Only the new file store is added; those storage primitives
are compiled or reviewed unchanged.

Its physical reservation is exactly
`64 + entries * 2 * (128 + max_payload + 16)` bytes, exposed by
`reservedFileBytes()`, independently of the logical payload quota. The maximum
is 4,203,584 bytes. First initialization writes that reservation in 256-byte
slices to a staging file, checks sync, and publishes only to an absent path.
Recovery scans a bounded number of banks, including streaming payload hashes;
it can read up to the complete reserved payload capacity. This is bounded
work, not a constant-time or measured device-startup promise. Invalid existing
headers, committed record integrity, version, file length or incompatible
limits fail closed; no recovery path formats or recreates an existing file.

Each slot has two banks. A mutation invalidates and syncs the older bank's
one-byte commit flag before overwriting it, syncs the new metadata/payload,
then sets and syncs the commit byte last. The previously selected bank remains
untouched. Explicit deletion commits a tombstone; reuse cannot resurrect the
old record after an interrupted write. The storage contract assumes successful
sync and single-byte write semantics supplied by the transport; arbitrary
physical bit loss or an SD card falsely reporting a completed sync is outside
the host evidence. No physical power-loss test is claimed.

The file provider retains no payload or RAM index. Its member buffers total
432 bytes; its host object size is reported by the probe (504 bytes on x86-64).
Metadata selection uses small fixed records. Composition must additionally
budget the hash context, actual SD driver/file implementation and call stack;
the host object size is not an ESP whole-path heap/stack measurement. File
handles are operation-scoped. Reads use caller buffers and verify retained
integrity before returning bytes; repeated small chunks trade additional
bounded disk hashing for no retained payload allocation.

`LinuxSqlitePropagationCustodyStore` owns a separate caller-selected SQLite
file; it never edits the chat or settings database. It uses FULL synchronous
DELETE-journal transactions, a 64-KiB page-cache target and an explicit
`max_page_count`. `databaseByteLimit()` exposes its main-file page budget;
the rollback journal and filesystem metadata require additional disk space
(budget at least another database-size reservation plus journal overhead).
The optional page budget is bounded to 4..4096 4096-byte pages. Recovery checks
the database and every record, quota and exact payload digest before opening
the provider. SQLite library/crypto heap use is a Linux capability, not an ESP
allocation model. A real `SQLITE_FULL` automatic rollback is treated as an
already closed transaction rather than an extra rollback error.

## Standalone verification

Use the exclusive `.codex-build/rns-acceptance/propagation-custody-store` cache:

```sh
cmake -S tests/rns_lxmf_interop/propagation_custody_store \
  -B .codex-build/rns-acceptance/propagation-custody-store
cmake --build .codex-build/rns-acceptance/propagation-custody-store -j2
ctest --test-dir .codex-build/rns-acceptance/propagation-custody-store -V
```

The small target compiles the real new providers and unchanged
`sd_record_file_io.cpp` with ASan/UBSan. The host SD runtime port uses actual
native files and fsync; it is explicitly not the physical SdFat driver. A
transport decorator injects every I/O position, including partial writes and
lost sync confirmation. SQLite tests use the actual native database, a trigger
for statement failure, a bounded real page budget for FULL and a forwarding VFS
for sync errors before/after the underlying native sync. CTest also runs fresh
OS processes for both backends to read/list, observe an indeterminate commit,
recover/retry under quota, delete, and verify deletion while retaining another
recipient's data. The exact 64-KiB and over-limit boundaries are included.

The full protocol, actual server adapter/proof ordering, end-to-end recipient
authentication, hardware build, SD power-loss behavior, RF and public PN
operation are not covered by this provider-only target. Independent review and
later integration are required; no whole G03/G04 acceptance is inferred.
