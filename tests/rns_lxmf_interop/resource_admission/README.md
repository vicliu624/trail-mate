# ESP small-resource admission probe

This probe compiles the complete production ESP resource advertisement, window,
hashmap update and resource-part methods, plus the incoming cancellation branch.
It uses the production LinkManager, close/cull paths, ESP-selected fallible
resource storage and aggregate admission leases. The heap_caps boundary is a
native allocation counter with deterministic allocation failure injection.

The build uses GCC, ASan/UBSan and `-fno-exceptions`. The cryptographic translation
unit uses the production OpenSSL backend on the native host; the resource and
session owners retain `ESP_PLATFORM`. Firmware, physical PSRAM and link handshake
authentication require separate integration evidence.

The Python oracle requires RNS 1.6.0 and LXMF 1.3.0. Upstream RNS Resource and Packet
objects generate compression, encrypted Tokens, advertisements, part hashes and
expected proofs, using an explicit link encryption collaborator. Final sends, UI,
envelope acceptance and application request/response generators are collaborators.
Nomad/PN response bytes pass through the actual pending-request owner handoff;
the probe does not claim durable page caching or downstream application decoding.
In particular, Delivery's `acceptVerifiedEnvelopeForDestination`,
`DecodedEnvelope` payload copy, signed-part buffer and `DecodedTextPayload`
allocations are not executed by this probe. Later PN
`processPropagationSyncResponse` message-list decoding and its
`appendRuntimeByteBufferCallback` allocations are also outside the tested closure.
These downstream paths require separate allocation-failure evidence; resource
layer success alone does not establish full F08 acceptance.

ESP supports at most 64 KiB decoded content and 64 KiB + 96 bytes wire framing,
160 parts, two live reservations per Link and four globally. Reserved receive
memory is limited to 3 MiB per Link and globally, including a 2500 KiB bound for
bzip2 small-memory workspace, simultaneous part/joined/plain/output buffers,
and metadata. Metadata limits are 16 KiB per Link and 32 KiB globally. Unsupported
split and resource-metadata transfers are rejected before content requests.
Nomad pages share this device limit; useful small byte-string pages and small
LXMF/PN payloads remain supported. Linux retains its independent shared capacity.
The 64 KiB data limit is distinct from the 3 MiB receive-memory reservation.
Reports record the expected maximum and the observed native heap_caps peak for
each case and for the full matrix. This includes checked bzip2 workspace
allocations; it does not assume that an exception-disabled ESP has sufficient
physical PSRAM. Every allocation remains allowed to fail and must reject cleanly.

Pending resource responses adopt the existing decoded buffer without allocating
or copying. The admission lease follows that owner until consumption, timeout,
Link closure or destruction. `resource_live` excludes ordinary pending-request
container/request-ID capacity, which existed before resource admission; retained
resource buffers and all leases must still be released. All allocations, including
ordinary container capacity, must reach zero when each scenario's session scope ends.

Configure and build this directory as a standalone or embedded CMake project
with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`,
then run the pinned oracle Python with:

```text
reference_resource_admission.py --probe <execution-path> --probe-local-file <locally-readable-binary> --source-revision <revision> --output <report.json>
```

Native Linux executes the probe directly. A Windows host targeting WSL can add
`--wsl-distribution <distribution>` and supply the Linux path as `--probe` and its
Windows-visible counterpart as `--probe-local-file`. No drive letter or WSL
distribution is hardcoded. Dependency provenance supports Unix Makefiles and
Ninja. The runner searches parent directories for the actual build-root cache
and `compile_commands.json`, selects only this target's compile records, and
checks `ESP_PLATFORM` and `-fno-exceptions` for the resource-owner translation
units. Makefiles dependencies come from the target's `.o.d` files; Ninja uses
`-t deps` at the actual build root, even when the probe lives in a subdirectory.
The existing CI generator can be retained. `resource_budget` and
`reference_resource_budget.py` provide the separate Linux reverse-capacity controls.
The generation and result manifests bind source hashes, extracted method hashes,
binary hashes, native exit codes and sanitizer output. Reconfigure after any source
change to regenerate the extracted methods before rerunning the oracle.
