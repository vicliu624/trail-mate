# G01 production ingress checkpoint

This standalone target covers the released A1 ingress portion of issue 130.
It does not register or run the full interop suite. Publication remains subject
to the licensing publication hold.

The executable links the actual ESP `AnnounceIngestor`, Linux
`LinuxReticulumIngress`, complete signature verification, path owner, shared
projection and delivery-cost decoder. Original signed announces remain intact
in the path archive. Application consumers receive the separately verified view;
an unknown or insufficient unenforced extension stays opaque.

PR checks execute the complete extracted ESP handler and Linux Network receive
method. LR checks execute the unchanged production guard prefixes, ending before
the first Link ID/session mutation. Their fixture counts crossing that boundary;
it does not emulate or claim acceptance of the remaining handshake, proof, or UI.
The separate object target compiles the complete Linux Network and Links sources.
Hardware logging/carrier declarations and side effects after the tested boundary
are explicit host substitutes. Cryptography is real.

Controls cover strict Plain/context/32-48-64 PR admission, forwarding-ID-independent
destination/tag replay identity, transactional pacing, full replay slots, TTL
wrap, required LR stamps before binding, 64/67-byte LR shape, original full
signature validation, application stripping, recipient cost, strict PN/track
consumers, stale material, identity/policy/interface invalidation, and cost expiry
without replay refresh. The unchanged older state program separately checks the
successor's `admitPath` compatibility. `reference.py` compares actual ESP/Linux
announce ingress against pinned RNS 1.6.0, using the existing immutable fixture.
LR enforcement remains active independently when announce/PR checking is off,
matching `RNS.Link.validate_request`; this combination has ESP, Network and
standalone Linux Links guard controls.

Run `run.py` with native Linux Python. It copies and hashes the complete local
source closure into the one reusable cache, configures only this project, records
every terminal exit/log, and checks that the copied inputs remain stable. ASan
and UBSan are enabled. Run `reference.py` with the pinned reference environment
afterward; its report binds the fixture, binary, oracle and source-freeze hashes.

`layout.cpp` is compile-only ESP ABI evidence, with declaration-only allocator
and carrier headers. It measures the actual ingress owner, typed view, state,
observation, policy, existing verifier/ingestor/result, and future job component.
It is not firmware execution, physical timing, stack high-water, or all-in memory
acceptance. The original G01 8 KiB cap still includes future pending signing,
handles, persistence/cache records and F12 continuation storage. Egress generation
and durable/versioned configuration remain separate B/C work. F02 delivery and
PN postage are separately owned and must appear in the wider ESP memory ledger.
