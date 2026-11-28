# Shared Linux runtime acceptance

This local correctness composition builds one `linux_ratchet_runtime` from the
actual production source. Ratchet, delivery-postage sender and incoming-worker
probes link that same target; none may create a second common runtime or import
an older archive with a different ABI. The two worker companions require explicit
options and remain off by default.

All runtime and helper C/C++ targets inherit address and undefined-behavior
instrumentation from this parent. Configure-only symbol probes provide ABI
metadata and are recorded separately from the instrumented runtime.

The primary integrator owns the source freeze and this build cache. Probe owners
must wait for its terminal build receipt, exact source/archive hashes and compiler
flags before replaying. Source-only fixtures are not native acceptance. The old
ratchet receipt describes its original encoder path; a new prepared-envelope
dispatch requires a wrapper bound to that real ABI and enforcing-recipient
controls. Incoming queue controls distinguish synthetic tokens from actual
received and durably committed messages.

After the coordinated source is frozen, the intended configure command is:

```text
cmake -S tests/rns_lxmf_interop/linux_runtime_acceptance -B .codex-build/rns-acceptance/linux-runtime -G Ninja -DCMAKE_BUILD_TYPE=Debug -DF02_BUILD_SENDER=ON -DTRAIL_MATE_INCOMING_WORKER_TESTS=ON
```

When using Ninja, retain compiler dependency files with
`cmake --build .codex-build/rns-acceptance/linux-runtime --target <targets> -- -d keepdepfile`.
The ratchet replay uses the linked objects' actual dependency files to bind
headers to the archive; a missing file must fail the handoff.

Build only the explicitly requested acceptance targets. Record each process's
terminal result and source/generated/object/archive/executable provenance. Each
owner supplies its pinned upstream replay and actual-path assertions; a green
configure, compile or proof alone does not establish message delivery or durable
business acceptance.

The licensing publication hold remains in force. This composition does not
dispatch remote CI, operate devices, upload artifacts, or publish packages.
The separately stopped G04 allocation-pressure driver is not part of this
composition.
