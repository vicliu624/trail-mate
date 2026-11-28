# G01 isolated network-stamp components and baseline

This probe replays the existing, immutable RNS 1.6.0 network-stamp fixture
(`upstream_fixture.json`, SHA256 `15cb83ffebba6f63445139b1576d92bc7b84c133984763620708ff84f079885a`)
into actual shared production `AnnounceVerifier`, `parseAnnounce`,
`buildPathRequest` and `computeLinkRequestId` implementations. It also tests new
header-only stamp math, verification and bounded generation components. The
fixture keeps its original component assertions. This directory is registered
with the root CMake project and reference runner; current endpoint acceptance
remains in the separate ingress/egress fixtures.

The signature callback uses OpenSSL Ed25519. RNS's own enforcing announce
validator supplies the comparison. All three stored announce fixtures have
valid signatures: the valid-stamp, unstamped and invalid-stamp cases. The current
shared verifier accepts all three at its signature/destination layer; the RNS
enforcing validator accepts only the valid-stamp case. This locates the absent
network-stamp gate; it is not a claim that signature verification is broken.

The current parser exposes the valid 18-byte network extension as application
data. The current path builder emits the supported legacy 32-byte payload without
the modern transport ID or stamp extension. A positive control confirms that the
existing Link ID computation already matches the official stamped-key 67-byte
Link Request. LR stamping requires key generation/validation and lifecycle work,
not additional stamp bytes in this packet.

The baseline and protocol-view tests reuse the earlier official `--fixture`
oracle JSON without regenerating its stamps. The separate jobs test generates
new native products and validates them with official RNS. Full ESP/Linux ingress and egress, enforcing peers,
generation budgets, replay windows and teardown lifecycle remain separate work
under issue130. Successful baseline execution is not G01 acceptance.

Configure this directory as a standalone CMake project and build
`network_stamp_audit`. Then use the pinned reference Python environment:

```text
reference_network_stamps.py --probe <execution-path> --probe-local-file <readable-binary> --source-revision <revision> --fixture <existing-oracle.json> --output <report.json> [--wsl-distribution <distribution>]
```

The report binds the source closure, fixture hash and binary hash, records the
native exit and sanitizer status, and distinguishes observed gaps from the
existing Link-ID positive control.

`reference_network_stamp_math.py` compares exact integer targets, equality and
adjacent digests, fractional mantissas, cost rounding and reported value against
RNS1.6.0. `reference_network_stamp_protocol.py` checks the separate application
view, checking/enforcement policies, strict PR shapes and LR stamp validation.
Both use `network_stamp_audit` with the same execution/source/output arguments.

`network_stamp_jobs` exercises the new four-slot, generation-bound, allocation-free
job owner. `reference_network_stamp_jobs.py` validates its generated detached
stamps and X25519 public/private pairs with official RNS and cryptography. Its
deterministic RNG and driven clock are explicit test ports. State checks cover
queue refusal, exact-request deduplication, cancellation/slot reuse, owner binding,
hard operation limits, expiry across clock wrap, crypto failure, deadline crossing
inside a callback and ready-result expiry. The 2ms scheduling target is checked
between crypto operations and is not a physical ESP timing bound.

`network_stamp_state` and `reference_network_stamp_state.py` check local bounded
replay/cost-cache policy. The 32-entry PR guard refuses new admissions while all
entries are live and expires after 60s. The 16-entry cost cache expires after 10min
and evicts its oldest entry when full; recall requires exact destination,
material hash and policy generation. Original-packet duplicates do not refresh
cost expiry, and an opaque tail or route that was not freshly accepted cannot
supply a cost. These smaller ESP bounds are explicit local policy; they do not
reproduce upstream's 16000-tag rotating-set capacity.

`reference_network_stamp_peers.py` feeds actual native job/codec output into
official `Identity.validate_announce`, `Transport.preprocess_inbound` PR stamp
enforcement/replay checks, and `Link.validate_request` including X25519, HKDF and
proof signing. PR post-validation dispatch and Link transmission, registration
and watchdog launch are explicit ports. The fixture identity signs the native
announce suffix as part of the complete signature domain. These checks reach
real official enforcement boundaries without creating interfaces or threads.
They still do not execute the existing ESP/Linux production endpoints.

Job results must become ready before announce-clock admission or outgoing LR
Link-ID/key binding. Production wiring, retry behavior, persistence and replay
state remain unaccepted until their actual endpoints and enforcing peers run.
