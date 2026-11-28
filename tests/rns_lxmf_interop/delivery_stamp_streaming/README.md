# Bounded recipient delivery-stamp prototype

F02/#118 isolated component/probe. This directory owns no existing sender,
peer-store, ticket, PN, network-stamp, root-runner or firmware code. It preserves
recipient-delivery semantics from pinned RNS 1.6.0 and LXMF 1.3.0 while avoiding
the retained 768,000-byte workblock. It is not whole-F02 or ESP acceptance.

## Algorithm and ownership

One noncopyable `Job` owns SHA-256 contexts and small fixed scratch. Each of
3,000 rounds hashes `message_id || MessagePack(round)` for the HKDF salt,
extracts the PRK and emits eight 32-byte HKDF blocks directly into the running
workblock SHA state. No round chunk or complete workblock is retained. Cloning
that base SHA state before appending each 32-byte nonce gives exactly
`SHA256(workblock || nonce)`, the official stamp test. The salt and HKDF loop
are implemented independently against the primary upstream algorithm.

Delivery uses message ID and 3,000 rounds. PN upload uses transient ID and a
separate 1,000-round profile; this job does not implement that path. Sources:
[LXMF 1.3.0 profile](https://github.com/markqvist/LXMF/blob/1.3.0/LXMF/LXStamper.py),
[RNS 1.6.0 expansion/target](https://github.com/markqvist/Reticulum/blob/1.6.0/RNS/Stamps.py),
and [HKDF](https://github.com/markqvist/Reticulum/blob/1.6.0/RNS/Cryptography/HKDF.py).

The immutable `Parameters` object must outlive every referencing job. The probe
supplies the authoritative 256-entry, 33-bit mantissa table from the pinned
oracle, verifies its digest, and records that digest. This shared table is
separate from `sizeof(Job)` and can become shared flash data in a future port.
Raw Q8 input retains all fractional entries. Target zero-cost `2^256` is
represented by `2^256-1`, which accepts exactly the same set of 256-bit digests.
All comparisons are inclusive, big-endian, full 256-bit comparisons. Cost
advertisement quantization and the difference between absent and zero cost
remain the eventual sender policy's responsibility.

The job is owned by one worker, with cancellation between polls. It is not a
concurrent object. `poll` clamps work to at most four expansion rounds and 256
nonce trials, with independent lower caller budgets. Expansion is fixed at
3,000 rounds and total search has an explicit trial limit. The clock is caller
provided monotonic uint32 milliseconds; timeouts are nonzero and at most
`INT32_MAX`, with subtraction supporting wrap. Entropy and hash callbacks must
be bounded and nonblocking; work-unit bounds are not a wall-clock guarantee for
an arbitrary backend or callback.

`begin` returns busy until terminal state is reset or a completed result is
taken. Cancellation, expiry, backend failure, entropy failure and exhausted
work limit cannot yield a stamp. `take` checks all 32 message bytes, all 16
recipient bytes, all 64 generation bits, current Q8 cost, and expiry before
copying a nonce. The caller must advance generation when its author, route or
recipient-policy snapshot changes, and pass the current binding/cost at take.
Failed binding checks leave output untouched. Successful take consumes the job.

## Native evidence

The SHA backend is explicit and fallible. The native default uses OpenSSL's
fixed `SHA256_CTX`; cloning and allocation properties of an ESP backend require
separate evidence. The probe injects failure at every hash operation in begin
and one expansion round, each search clone/update/final, and diagnostic prefix
clone/final. It checks visible terminal backend failure and no attachable stamp.
Lifecycle controls cover busy, zero budgets, work-limit, cancellation during
expansion/search/complete, expiry at boundaries and wrap, complete-result expiry,
first/last-byte binding changes, high generation bits and changed cost.

The official differential checks every fractional table entry at several
exponents, cap/invalid costs, target-1/target/target+1, and prefix SHA state at
rounds 0/1/127/128/129/255/256/257/2999/3000. This includes both MessagePack width
transitions. Two message IDs at costs 0/3.25/8/12.5 compare deterministic first
winning nonces and trial counts, then validate through real RNS and LXMF APIs.

During job methods, C++ new and OpenSSL allocation hooks reject and count
attempts. The job contains no dynamic containers or allocation calls. Reported
memory separates job storage, shared parameters, entropy fixture, compiler
native per-function stack usage, and process/library memory. Static prototype
jobs used by failure tests are test infrastructure, not an application slot pool.
Per-poll wall and thread-CPU times, total poll CPU time, and maximum observed
work deltas are measured with sanitizers. These native measurements do not
establish ESP stack/heap/OOM, watchdog, latency or product budgets.

## Run and provenance

Use the already established scenario cache, rather than creating another copy:

```sh
cmake -S tests/rns_lxmf_interop/delivery_stamp_streaming \
  -B .codex-build/rns-acceptance/delivery-stamp-streaming
cmake --build .codex-build/rns-acceptance/delivery-stamp-streaming -j 2
python tests/rns_lxmf_interop/delivery_stamp_streaming/reference.py \
  --probe "$PWD/.codex-build/rns-acceptance/delivery-stamp-streaming/delivery_stamp_streaming" \
  --probe-local-file .codex-build/rns-acceptance/delivery-stamp-streaming/delivery_stamp_streaming \
  --source-revision "$(git rev-parse HEAD)+WIP" --output /tmp/delivery-streaming.json
```

Install the repository's pinned reference requirements. The driver supports
the existing optional WSL CLI convention. It records exact configuration input,
object, binary, compiler/sanitizer, oracle-source and transcript hashes, checks
source/binary stability, and rejects stale object/link timestamps. ASan+UBSan
and disabled recovery cover the C++ prototype, with no exclusions. The system
OpenSSL shared library uses its own build; its compile/runtime versions are
recorded. A full workblock exists only in the independent Python oracle.

The actual RNS source file matches the primary 1.6.0 tag. Its raw file hash and
`inspect.getsource()` text hash differ only because the file lacks a final LF
and Python's linecache adds one. That sampling difference is not evidence of
an environment change. An earlier variant/reinstallation inference was incorrect
and is explicitly corrected in the issue/evidence history. Read-only AST review
confirmed agreement for `cost_to_fp`, `target_from_fp`, `stamp_workblock`,
`stamp_valid` and all 256 table entries. Actual file/function, loaded-code and
native shared-library hashes are recorded with before/after stability checks,
instead of inferring source identity from a version string or normalized text.

Recipient cost/ticket persistence, ticket authentication/expiry, real asynchronous
sender wiring and enforcing-recipient acceptance remain outside this prototype.
