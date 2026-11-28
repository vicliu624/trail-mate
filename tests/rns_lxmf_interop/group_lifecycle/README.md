# GROUP edit persistence acceptance

This suite exercises one bounded GROUP metadata/key edit without changing the
AppConfig layout or introducing a second canonical metadata repository.

The Linux probe extracts the actual shared save/delete callbacks and actual
Linux configuration owner methods. It links the real SQLite settings provider;
the only write interception surrounds completed blob calls. A fresh process is
started for every step. Five durable boundaries are tested for create, delete
and key replacement: preparation, key effect, canonical metadata effect,
commit decision and journal retirement. Crashes after real SQLite commits and
failures before/after successful writes exercise recovery uncertainty.
Recovery itself is interrupted at its durable boundaries, including repeated
restart, rollback, committed-state recovery and recoverable I/O failure.

The ESP probe compiles the complete actual Preferences helpers and AppConfig
save/load owners, common blob/checked-clear provider, AppContext preload/persist
methods, working-config restore/web-commit entries, working-config reset/sync
methods, the full Settings reset owner and the shared factory-reset UI callback.
Typed Preferences operations, the
NVS API and canonical file durability boundaries are simulated. NVS blob writes
and erases can take effect before commit acknowledgement; namespace erasure
can fail or lose power after a prefix. No test assumes whole-namespace atomicity.

The no-SD tests reproduce the original real-provider counterexample's save and
reboot path, verify four visible groups with their keys, delete/reuse capacity,
and retain disabled groups. GROUP Saved requires both canonical persistence and
a matching bounded metadata fallback mirror, even when generic SD persistence
has already promoted its authoritative document. A failed acknowledgement with
a successful bounded readback is distinguished from a missing, mismatched or
unreadable mirror. Corrupt mirrors fail closed without deleting unknown keys;
a valid SD document remains authoritative and can refresh its mirror.

Reset tests retain a private durable intent outside the erased namespaces,
reject old-RAM saves while pending, retry interrupted recovery before hydration,
and protect the announcement clock and persistent author identity namespaces.
A no-SD reset followed by new no-SD state and reinsertion of the old card must
not restore the old group. These tests do not certify physical NVS or SD power
cuts, the full TMS parser/file-promotion helpers, task scheduling, complete UI
rendering, target memory usage or end-to-end radio behavior. The earlier fixture
that copied all GROUP fields into a substitute Preferences mirror was too
optimistic and is superseded by these actual-owner tests.

Pending reset keeps the existing radio key cache alive until the requested
restart; the gate isolates persistent configuration writes and group edits.
This suite does not claim immediate radio-endpoint cache zeroization before
restart. The new metadata snapshot is 212 bytes, allocated temporarily on the
heap; comparison uses two snapshots while the existing edit journal owns its
separate bounded buffer. Relevant firmware builds remain the memory gate.

The separate edit-handle probe covers ordinary legacy commit behavior,
non-writing admission, moves, cancellation and retained-lock persistence.

```sh
cmake -S tests/rns_lxmf_interop/group_lifecycle -B .codex-build/group-lifecycle -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build .codex-build/group-lifecycle --parallel 2
ctest --test-dir .codex-build/group-lifecycle --output-on-failure
```

Linux restart results and source/binary hashes are retained in the build
directory. Generated source fragments and their manifests bind the exact
production paths used by each probe. Tests use synthetic destinations and
public test secrets only. No radio packet, configuration or device key is
changed by this suite. Independent integration, relevant target builds and
acceptance of the broader F03/G03 requirements remain separate gates.
