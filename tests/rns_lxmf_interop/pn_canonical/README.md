# Incoming PN postage canonicalization

The production `lxmf_propagation_postage.h` is an input-validation seam for the
existing ESP propagation service. It is header-only because platform composition
selects the fixed SHA context type. It includes F02's production
`lxmf_stamp_work.h` and `lxmf_stamp_target.h`; it neither includes the accepted
test prototype nor duplicates its HKDF/target implementation.

This explicit profile is LXMF PN **32-byte outer postage**, with the
**1000**-round PN workblock for nonzero cost. RNS detached14-byte transport stamps and recipient
delivery3000-round/fifth-field stamps are separate. The recipient ciphertext,
including any inner fifth field, is opaque and is never decrypted or changed.

The strict pinned minimum is input size greater than112+32 bytes. The configured
input cap includes the outer32 and is never greater than65536. The surrounding
decoder/owner must still enforce its existing whole-batch and resource limits;
this seam grants no new large-resource capability. Cost0 still requires PN32
framing, the complete canonical SHA256 and a fresh owner/policy lease. Like the upstream profile, it cannot auto-detect an
arbitrary unstamped legacy blob: at cost0 any32-byte nonce meets the target.
The caller must explicitly select the profile from its actual service policy.

`PnPostageValidator<PlatformSha256>` implements the agreed
`IPropagationPostageValidator` interface. Calls incrementally hash the candidate
canonical bytes, then stream the PN workblock into SHA256 and validate the known
outer nonce. Each call clamps canonical-input hashing to1024 bytes in256-byte
slices and expansion to4 rounds. Workblock prehash reuses the same scratch
context; no256000-byte workblock or third SHA context is retained.

The successor optimizes only an explicit trusted local `cost_q8 == 0`. After
successful canonical hash finalization and a fresh lease check, it exposes the
original canonical view with zero expansion rounds. The inclusive zero-cost
target accepts every256-bit product. Pinned upstream still computes the1000
rounds and a stamp value; this is a predicate-equivalent implementation
optimization, not a claim that upstream skips them. This interface promises no
stamp value. Adding such a promise would require revisiting the shortcut.
Unknown peer policy cannot select it, and no incoming bytes supply its cost.
Every nonzero cost retains the original1000-round and nonce-hash path.

The typed results are Pending, Invalid, Unavailable and Validated. Output is
cleared for every other result. The Validated view borrows only the unchanged
canonical prefix and carries full transient32, destination16, separate retained
payload SHA256 and the exact owner/policy binding. In this retained-unstamped
profile payload hash equals transient, but the custody port assumes no equality.
Two valid postage suffixes for the same canonical blob yield the same exact
retained bytes and therefore can resolve as durable Duplicate.

The lease callback must validate a live reservation token, actual resource/link
incarnation or packet-slot generation, policy generation, exact input subspan
and immutable retained buffer. Its context outlives the job. It must identify
retirement without dereferencing a freed input. Each budgeted step and view
exposure rechecks the lease and unsigned elapsed timeout. Timeout is at most
INT32_MAX milliseconds. A different live owner cannot steal the single Pending
slot. Cancel, owner retirement and expiry invalidate output; reset is explicit.

The G03 consumer must retain the complete original stamped batch and its
resource/admission owner, or a bounded owned packet slot, across Pending ticks.
It may not retain temporary decrypted stack output. It must commit a validated
view synchronously under the same live lease and serialized custody guard,
reset the validator only after consumption or explicit retirement, and keep an
accepted-prefix cursor only inside the same immutable batch owner. A new
network retry revalidates postage and uses provider exact durable Duplicate.
Original full transport bytes remain the ResourceHash/ResourcePrf domain;
canonicalization never rewrites that input.

On the native Linux fixed-SHA backend, the job is696 bytes including224 bytes
for two112-byte contexts; other state/scratch is472 bytes. The software backend
uses728 bytes including two128-byte contexts on this native host. Original admitted
payload, custody provider, its hash/SD driver, response buffers and call stacks
are additional budgets. This is not an ESP whole-path measurement or approval
to reuse G01's separate4008-byte budget. The platform SHA context has a128-byte
compile-time cap, and the job has a1024-byte cap. ESP composition still needs
its real fixed backend and actual consumer/admission acceptance.

The isolated `pn_canonical` target compiles the actual production template with
ASan/UBSan and the F02 Linux SHA backend. `pn_canonical_software` uses the actual
bounded software backend and the same checks. Ordinary lifecycle checks cover bounded
steps, foreign-owner rejection, policy retirement, expired/wrapped clocks,
cancellation, no view before validation and explicit crypto-backend failures.
These are normal correctness cases; no allocation/OOM/pressure driver is used.
`reference_pn_canonical.py` uses pinned official LXStamper generation and
validation to check17 canonical/profile/boundary cases, including fractional Q8
targets, two valid suffixes for one canonical blob, arbitrary zero-cost nonce
extremes and the65536-byte cap. Zero-cost lifecycle controls also cover retirement
during hash finalization, hash failure, cancellation and policy replacement.

The historical predecessor's first oracle run returned all verdicts but lost stderr capture to a Windows
GBK reader exception. It is superseded by the raw-byte-capture replay, which
retains stdout/stderr sidecars and hashes. The unchanged native lifecycle run
and corrected oracle replay share the exact predecessor binary/header hashes.
Its20e13 receipt and exact source remain unchanged. The successor has separate
source, binaries and evidence; its zero expansion counters do not relabel that
historical775-check/14-case run. The actual
G03 server consumer, owner pump, provider and proof ordering must pass together
at the vertical checkpoint; component-only success does not close G03/G04.
