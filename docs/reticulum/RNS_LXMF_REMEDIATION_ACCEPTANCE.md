# RNS/LXMF remediation acceptance and source lineage

This summary reconciles the original eighteen-requirement remediation with its
published source history. It was added during the 2026-12-11 integration of the
public branch and separately preserved local development history.

The [original audit](RNS_MECHANISM_FUNCTIONAL_AUDIT_2026-11-12.md) is historical:
its findings and measurements refer to the source revisions recorded there.
The full chronological review ledger is retained in the maintainer's local
history. This summary does not reproduce its intermediate counts, internal
coordination or superseded publication conditions as current requirements.

## Accepted requirements

The original ledger reached **18/18 accepted** for the applicable RNS/LXMF scope
delivered by [PR #140](https://github.com/vicliu624/trail-mate/pull/140).
[Tracker #116](https://github.com/vicliu624/trail-mate/issues/116) records the whole
decision and [G05 #134](https://github.com/vicliu624/trail-mate/issues/134) records
the final integration evidence. Acceptance of these requirements is separate
from firmware/store release and the separately retained LXST changes.

| ID | Requirement | Issue |
| --- | --- | --- |
| F01 | Canonical LXMF signatures and message identity | [#117](https://github.com/vicliu624/trail-mate/issues/117) |
| F02 | Recipient delivery stamps and private tickets | [#118](https://github.com/vicliu624/trail-mate/issues/118) |
| F03 | GROUP encryption and recoverable configuration/key persistence | [#119](https://github.com/vicliu624/trail-mate/issues/119) |
| F04 | Pending-delivery proof admission over TCP/Auto | [#120](https://github.com/vicliu624/trail-mate/issues/120) |
| F05 | Unknown-destination discovery over eligible LoRa carriers | [#121](https://github.com/vicliu624/trail-mate/issues/121) |
| F06 | Trusted announcement time, bootstrap and persistence | [#122](https://github.com/vicliu624/trail-mate/issues/122) |
| F07 | Ingress-scoped path responses and bounded amplification | [#123](https://github.com/vicliu624/trail-mate/issues/123) |
| F08 | Bounded ESP resource/consumer allocation and failure handling | [#124](https://github.com/vicliu624/trail-mate/issues/124) |
| F09 | Reclaim closed Link slots before live owners | [#125](https://github.com/vicliu624/trail-mate/issues/125) |
| F10 | Healthy Link lifetime and unified retirement | [#126](https://github.com/vicliu624/trail-mate/issues/126) |
| F11 | Ordinary LXMF text with optional fields | [#127](https://github.com/vicliu624/trail-mate/issues/127) |
| F12 | Carrier-specific announcement completion and retry | [#128](https://github.com/vicliu624/trail-mate/issues/128) |
| F13 | Four-hour production CLI listener announcement default | [#129](https://github.com/vicliu624/trail-mate/issues/129) |
| G01 | Current RNS network-stamp interoperability | [#130](https://github.com/vicliu624/trail-mate/issues/130) |
| G02 | Advertised ratchets for Linux propagated delivery | [#131](https://github.com/vicliu624/trail-mate/issues/131) |
| G03 | Durable product acceptance and message outcomes | [#132](https://github.com/vicliu624/trail-mate/issues/132) |
| G04 | Accurate supported messaging/product capability claims | [#133](https://github.com/vicliu624/trail-mate/issues/133) |
| G05 | Maintained upstream differential probes and integration CI | [#134](https://github.com/vicliu624/trail-mate/issues/134) |

ESP resource acceptance covers supported small resources and early bounded
rejection of unsupported/oversized resources. It does not claim ESP large-resource
streaming or unrestricted attachment/rendering parity.

## Published revisions and evidence

PR #140 assembled the reviewed source at `2bf2f248`, with subsequent maintained
fixture/CI repairs through `35ff71ce`. The publication deliberately used new
commits rather than merging the entire local implementation ancestry. Its
published merge is
[`00a606ff`](https://github.com/vicliu624/trail-mate/commit/00a606ffb216243933d47e8d4959f3f48bc7afaf).

- The [PR-head source CI](https://github.com/vicliu624/trail-mate/actions/runs/46165536454)
  passed the actual core, Token, consumer and IFAC jobs.
- The [PR-head simulator](https://github.com/vicliu624/trail-mate/actions/runs/46165542118)
  passed all 161 tests, and [GCC/Clang checks](https://github.com/vicliu624/trail-mate/actions/runs/46165542104)
  passed before merge.
- The [merged source CI](https://github.com/vicliu624/trail-mate/actions/runs/46166377158),
  [simulator](https://github.com/vicliu624/trail-mate/actions/runs/46166377218) and
  [GCC/Clang checks](https://github.com/vicliu624/trail-mate/actions/runs/46166377187)
  also passed at the merge revision.

Those records include root CTest 30/30, focused Node 25/25, official Token 146/146
for each backend, the complete ticket vertical, PN custody/replay/retry, and the
consumer allocation gates known 14/14, unknown 16/16 and PN 118/118. Skipped duplicate
PR jobs are not counted as successful validation. Earlier failed source and
simulator runs remain linked from the tracking issues.

The later [PR #142](https://github.com/vicliu624/trail-mate/pull/142) upgraded the
reference cryptography dependency to 50.0.0, synchronized oracle pins and made
the ticket negative control deterministic. The public integration baseline is
[`3633c2a9`](https://github.com/vicliu624/trail-mate/commit/3633c2a934dddda00abe91feb28ac3b4ef26cfce);
its [source CI](https://github.com/vicliu624/trail-mate/actions/runs/46369379720)
passed. The history integration retains these later fixes and the current
platform synchronization facade; it does not restore superseded test fixtures
or the old dependency pin.

## Preserved development and publication boundaries

The general call-preparation runtime and its tests are already in the public
baseline. Separately developed call transport/stamp-preparation wiring and
the eight LXST interoperability fixture/oracle files remain in the maintainer's
preserved local history. They are not implicitly published by merging an old
local branch, and the source CI profile does not claim complete LXST/call
compatibility. See [LICENSING.md](../../LICENSING.md) for distribution scope.

The historical `cardputer-zero-v1.2.4` / `cardputer-zero-hotfix-v2` release gates
are also retained separately. That exact-tag policy was a Zero-specific release
plan, with the CM0 package in its excluded groups; it is not a general CM0 or
current multi-device release policy.

The December history integration carries attribution, contributor workflow,
historical audit context and a regenerated NVS inventory. It makes no production
protocol change. Existing local feature work and later dead-code changes are
integrated independently rather than being mixed into protocol-history commits.

## Evidence limits

The recorded physical Zero check used an actual ARM Worker with UBSan and active
assertions over a private software carrier. The startup/idle period lasted
120.935 seconds and the cold-session restart lasted 10.198 seconds. Each produced
one delivery announce of 181 bytes, reached READY
and exited0 with empty stderr. The earlier ARM ASan failure before READY remains
a nonpass. This is not physical RF reconnect, long-period timing or a hardware
run of every later source revision. The explicitly waived three-device RF test
was not a completion blocker.

Target compilation and other local results retain their original producers and
limits. The ordinary common-runtime handoff's 106 standard-library prehash gap
is not relabeled a FULL producer replay. None of these statements alone claims
a released firmware package, completed store publication or current Project
field synchronization.
