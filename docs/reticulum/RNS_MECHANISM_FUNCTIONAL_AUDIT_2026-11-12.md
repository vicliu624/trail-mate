# RNS/LXMF mechanism and functionality audit — 2026-11-12

> Historical audit, preserved during the 2026-12-11 history integration. Findings
> below describe the explicitly recorded November source revisions, not unresolved
> defects in the current branch. The applicable RNS/LXMF corrections were later
> published in [PR #140](https://github.com/vicliu624/trail-mate/pull/140).
> See the [acceptance summary](RNS_LXMF_REMEDIATION_ACCEPTANCE.md) for the published
> scope, exact source/CI references and the separately retained call/LXST boundary.
> Historical test counts and limitations below retain their original meaning.

## Result and scope

This review found **13 current defects** in supported behavior, plus five
compatibility, reliability, or product-boundary items that need explicit decisions.
The periodic device announce interval has already been changed to four hours;
issue #112's original two-minute device default is not present in this snapshot.
The CLI listener still defaults to two minutes.

Reviewed Trail Mate revision: `29ea91ea5c955347aada3e82d67cc636b0a3fbf8`,
branch `codex/pager-recovery-main`. The audit did not modify production code.
Unrelated working-tree changes were preserved.

Coverage includes shared packet/envelope codecs, ESP transport/interface admission,
announces, discovery, identity persistence, proofs, links, resources, propagation
client/service boundaries, Linux ingress/outgoing/link/resource paths, browser
directory connection behavior, Python directory services, and reference-test scope.
This is a source audit with native behavioral probes, not a physical-radio or
end-to-end Sideband/NomadNet interoperability certification.

Canonical sources inspected:

- [Python RNS Transport](https://github.com/markqvist/Reticulum/blob/16621a78e35e2ba5156c72af7fe492458ba092d5/RNS/Transport.py)
- [Python RNS Destination](https://github.com/markqvist/Reticulum/blob/16621a78e35e2ba5156c72af7fe492458ba092d5/RNS/Destination.py)
- [Python RNS Identity](https://github.com/markqvist/Reticulum/blob/16621a78e35e2ba5156c72af7fe492458ba092d5/RNS/Identity.py)
- [Python RNS Link](https://github.com/markqvist/Reticulum/blob/16621a78e35e2ba5156c72af7fe492458ba092d5/RNS/Link.py)
- [Python RNS Resource](https://github.com/markqvist/Reticulum/blob/16621a78e35e2ba5156c72af7fe492458ba092d5/RNS/Resource.py)
- [Python LXMF LXMessage](https://github.com/markqvist/LXMF/blob/fbcb6424504c9159da06b87f591aa87af8019ce6/LXMF/LXMessage.py)
- [Python LXMF LXMRouter](https://github.com/markqvist/LXMF/blob/fbcb6424504c9159da06b87f591aa87af8019ce6/LXMF/LXMRouter.py)
- [RNS interface and rate-control manual](https://reticulum.network/manual/interfaces.html)

The current manual is RNS 1.6.0 and upstream LXMF reports 1.3.0. The repository's
behavior audit states RNS 1.4.0 / LXMF 1.1.0; CI independently checks selected
IFAC/resource behavior against RNS 1.5.4. Those are different coverage claims.

Priority meanings: P1 affects supported message delivery, confidentiality,
network behavior, or device availability and should be addressed before broad
interoperability claims; P2 is a narrower functionality or robustness defect.
"Confirmed" means demonstrated by current source or the identified native probe;
it does not mean reproduced over a physical network.

## Confirmed defects

### F01 — Stamped LXMF messages use the wrong signing domain (P1)

**Platforms:** ESP and Linux/shared LXMF codec.

Upstream computes the message hash/signature from the first four payload fields.
An optional fifth stamp field is appended afterward and removed/repacked during
receive verification. Trail Mate passes the complete received payload, including
the fifth field and five-element array header, to `buildSignedPart()`.

Evidence: `modules/core_chat/src/infra/lxmf/lxmf_wire.cpp:2326–2384`,
`platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp:9499–9512`,
`platform/linux/common/src/chat/linux_reticulum_links.cpp:617–625`.
Compare upstream `LXMessage.pack()` and `unpack_from_bytes()`.

**Effect:** A valid stamped message from a known author fails verification. On
ESP, the signature-failure path returns transport acceptance without committing
the message. Source-unknown ESP text can instead receive an incorrect message
hash, undermining stable duplicate identity.

**Verification:** Native probe confirmed that the parser accepts the stamp but
the helper computes a hash different from the canonical four-field domain.

**Fix direction:** Normalize the signing/hash payload separately from the wire
payload; retain stamp data separately. Add independently signed upstream vectors
with absent, nil, and nonempty fifth fields for direct and propagated delivery.

### F02 — Recipient delivery stamp requirements are discarded (P1)

**Platforms:** ESP and Linux/shared announce projection and outgoing envelopes.

`projectVerifiedAnnounce()` parses `has_stamp_cost` and `stamp_cost` and explicitly
discards both. `PeerInfo` has no delivery-stamp requirement. Outgoing text/custom
envelopes are four-field payloads without delivery-stamp generation or ticket use.
The implemented propagation-node upload stamp is a different mechanism.

Evidence: `modules/core_chat/src/infra/lxmf/lxmf_announce_projection.cpp:195–215`,
`modules/core_chat/include/chat/infra/lxmf/lxmf_runtime_state.h:27–40`,
`modules/core_chat/src/infra/lxmf/lxmf_wire.cpp:876–904`,
`platform/linux/common/src/chat/linux_reticulum_outgoing.cpp:46–61`.

**Effect:** Sending to a recipient enforcing its announced LXMF stamp requirement
can fail despite a working route and link. Current user-visible outcomes do not
explain the missing recipient stamp.

**Fix direction:** Persist recipient costs, implement bounded asynchronous delivery
stamp generation and ticket handling, and expose unsupported/cost-limit failures.

### F03 — GROUP packets contain plaintext instead of group encryption (P1)

**Platform:** ESP configured Reticulum groups.

`buildGroupMessagePacket()` signs an LXMF envelope and places its unencrypted tail
in a packet marked `DestinationType::Group`. Receive performs no group token
decryption. Group configuration stores a name/hash/enabled flag and no symmetric
group key. Upstream GROUP destinations encrypt/decrypt using a shared symmetric
key; a signature does not provide confidentiality.

Evidence: `platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp:7355–7425`
and its GROUP receive branch at `4450–4490`; group config in
`modules/core_chat/include/chat/domain/chat_types.h:510–515`.

**Effect:** Group text is readable on the bearer and does not interoperate with
an ordinary RNS GROUP destination performing standard decryption.

**Fix direction:** Implement shared-key group semantics and key lifecycle, or
explicitly redesign this as a distinct application extension with accurate
confidentiality claims. Changing only the packet label is insufficient.

### F04 — ESP Wi-Fi ingress drops ordinary pending message proofs (P1)

**Platform:** ESP TCP/Auto ingress for opportunistic single-packet delivery.

`handleProofPacket()` resolves delivery receipts through
`delivery_attempt_ledger_.findReceiptByProofHash()`. The earlier
`shouldProcessWifiIngressPacket()` gate admits proofs only for reverse paths or
ping receipts and never checks that delivery ledger.

Evidence: adapter `3754`, `4590–4640`, `7708–7713`; direct receipt registration
at `1174`.

**Effect:** An ordinary HEADER_1 proof for an outgoing direct packet can be
discarded before signature verification, leaving an actually received message
without a Delivered outcome. Link-addressed proofs have a separate admission path.

**Verification:** A probe compiled the exact extracted admission method and
confirmed rejection of the ordinary proof shape with a pending direct receipt
and no ping/reverse-route entry.

**Fix direction:** Admit pending delivery proofs through the ledger and test the
whole admission-to-receipt path, including invalid signatures.

### F05 — Unknown destinations are discovered through IP only (P1)

**Platform:** ESP LoRa-only usage.

`sendPathRequestForDestination()` invokes `routeAndSendPacket(..., false, true)`;
the final `true` selects `sendPacketWifiOnly()`. By contrast, `sendPathRequest(PeerInfo&)`
can use LoRa. Pasting an unknown full destination hash enters the IP-only helper.

Evidence: adapter `2292–2304`, `6879–6960`, `7523–7547`;
`platform/esp/arduino_common/src/chat/infra/reticulum/reticulum_interfaces.cpp:2019`.

**Effect:** A LoRa-only user cannot actively discover a previously unknown
destination through that path. Similar unknown-author/business-discovery calls
inherit the same carrier restriction. Passive reception of a later announce
can mask the problem.

**Fix direction:** Make carrier policy explicit per operation: generic chat
discovery should use enabled eligible carriers; Wi-Fi-only calls can retain
their documented bearer restriction.

### F06 — Announce freshness falls backward after an unsynchronized reboot (P1)

**Platform:** ESP without valid UTC.

`currentTimestampSeconds()` falls back to `millis()/1000`, and `sendAnnounce()`
writes that value into the final five bytes of the random blob. RNS uses those
bytes as the announcement's emission timebase. Previously heard epoch-time or
longer-uptime announces therefore dominate the rebooted device's new announce.

Evidence: adapter `4010–4018`, `10085–10092`;
`modules/core_chat/src/infra/lxmf/lxmf_transport_runtime.cpp:117–143`;
upstream Transport's path-timebase comparisons.

**Effect:** Rediscovery/route updates can fail until old path state expires or
the device regains suitable time. Message timestamps also inherit the uptime
fallback, which should not be presented as UTC.

**Verification:** Native path-acceptance probe rejected a fresh random blob with
60-second reboot uptime after a prior epoch-time announce.

**Fix direction:** Separate protocol emission time from local scheduling time;
use a persisted monotonic emission floor plus valid clock recovery, with defined
behavior when no trustworthy epoch is available.

### F07 — Path responses escape the incoming interface and lack scoped control (P1)

**Platform:** ESP with multiple interfaces, including IP/LoRa and multiple IP peers.

`handlePathRequestPacket()` responds immediately with `sendAnnounce(PathResponse)`.
That path calls the general interface fan-out sender instead of the incoming
interface. It does not use the periodic announce scheduler, a destination/tag
response cache, or a response airtime limiter. Generic packet deduplication
does not coalesce requests with different tags.

Evidence: adapter `4948–5012`, `4078–4081`, `7523–7547`;
compare upstream Transport's `attached_interface` path-response dispatch.

Independent current-source verification now passes **12/20** baseline cases and
fails eight. The fixture includes the real dispatcher duplicate-check/remember
fragments and actual PathManager: identical request replay is correctly filtered.
Seven failing cases emit on non-requesting interfaces; a new-tag burst causes
eight LoRa send attempts for eight queries in 7 ms of test clock. Single-interface,
call-on-LoRa rejection, unknown/tagless destination, legacy request and later-query
controls pass. Every emitted response validates with official RNS1.6. Its actual
`path_request`/`Destination.announce` control retains the requesting interface.
See `independent-path-response-baseline-results.json` in the dated reviewer
scratch directory. Radio/socket acceptance is a collaborator; this does not
claim eight physical RF transmissions within 7 ms or measure hardware airtime.

**Effect:** Requests arriving over TCP can consume LoRa airtime and solicit
repeated signed announces even though the periodic timer is four hours.

**Fix direction:** Bind replies to the requesting interface and add bounded
tag/destination coalescing and per-interface response budgets. Preserve legitimate
on-demand path responses rather than applying the four-hour periodic interval.

### F08 — Multi-segment resource assembly has no aggregate memory ceiling (P1)

**Platform:** ESP multi-segment resource path/shared assembly helper.

`initialiseIncomingResourceTransfer()` caps each segment's advertised data and
transfer sizes at 3 MiB and accepts up to 256 segments. The assembly helper
unconditionally appends each segment without checking aggregate bytes against
that ceiling or another session/global memory budget. Its stored total segment
count/flags are also not fully bound to subsequent segment metadata.

Evidence: `modules/core_chat/src/infra/lxmf/lxmf_resource_runtime.cpp:201–255`,
`453–502`; ESP adapter `6440`; allocator failure behavior in
`modules/core_sys/include/platform/memory/psram_allocator.h:17–23`.

**Effect:** Individually accepted segments can exhaust PSRAM; allocation failure
can throw or abort depending on build configuration. Single-segment ceilings
do not bound the complete resource.

**Verification:** Two 2 MiB payloads assembled into 4,194,304 bytes, exceeding
the declared 3,145,728-byte ceiling.

**User clarification, 2026-11-12:** ESP32 does not support receiving large
resources. Existing split assembly code is not a product promise to accept
large transfers. The shared 3 MiB wire ceiling is not an ESP safe allocation
budget.

**Fix direction:** Establish the actual supported ESP small-resource limit;
reject oversized or unsupported multi-segment resources before large allocation
or content requests, with a clear rejection and complete cleanup. Enforce
resource, session, and global budgets for supported small transfers, bind
metadata, and do not acknowledge rejected data as successfully delivered.
Do not add ESP large-resource streaming/storage reception to close this item.
Linux resource capabilities and supported product promises are reviewed
separately.

### F09 — Connection capacity eviction can discard a live link before a closed one (P2)

**Platform:** Shared LinkManager, reachable from ESP incoming link requests.

`ensureCapacity()` erases the first unpreserved session without preferring Closed
sessions or completing a normal close/failure lifecycle. ESP invokes it when
opening incoming links; its normal table limit is 12.

Evidence: `modules/core_chat/src/infra/lxmf/lxmf_link_manager.cpp:78–110`;
ESP adapter `4831–4856`.

**Effect:** Additional links can disrupt active transfers or calls and orphan
operation/outcome bookkeeping. The defect occurs even if a closed slot exists.

**Verification:** With an Active session followed by a Closed session at a
two-session limit, admitting a third session removed Active and retained Closed.

**Fix direction:** Reclaim closed sessions first and reject excess live links or
evict only through explicit closure/notification policy.

### F10 — Final culling silently removes healthy long-lived links (P2)

**Platform:** ESP link maintenance/shared lifecycle helpers.

The Active lifecycle checks stale/keepalive state, but the subsequent final cull
removes sessions older than an absolute ten-minute TTL regardless of current
traffic. The five-minute generic idle limit can also conflict with a six-minute
adaptive keepalive interval. The final erase does not execute the adapter's
normal close side effects.

Evidence: adapter constants `86–97`, maintenance at `9211–9342`;
`modules/core_chat/src/infra/lxmf/lxmf_link_runtime.cpp:208–310`.

**Effect:** Long calls, persistent links, or slow transfers can disappear despite
healthy recent traffic, without consistent close/outcome signaling.

**Verification:** A currently active non-stale session with fresh inbound/outbound
timestamps was removed solely because its creation time exceeded ten minutes.

**Fix direction:** Use one lifecycle decision/close path; distinguish handshake,
stale, operation, and idle deadlines from optional maximum connection lifetime.

### F11 — Linux rejects text messages with any ordinary LXMF fields (P1)

**Platform:** Linux direct and propagated text materialisation.

`materialiseVerifiedText()` returns false whenever `fields_empty` is false.
The custom-data path has an explicit handler, but text with telemetry, tickets,
or an unknown compatible extension still fails instead of preserving text and
handling/ignoring its optional metadata. ESP already accepts text with fields.

Evidence: `platform/linux/common/src/chat/linux_reticulum_links.cpp:629–638`,
`660–674`; shared parser at `lxmf_wire.cpp:2479–2521`.

**Effect:** A valid text message from an interoperable client can fail based
solely on attached metadata; fields-free tests do not cover this case.

**Fix direction:** Separate unsupported custom-message types from ordinary text
with optional fields, and exercise real upstream field-bearing envelopes.

### F12 — Announce batch completion can retry successful delivery every 30 seconds (P1)

**Platform:** ESP multi-interface discoverability.

`maybeAnnounce()` retries an entire batch until delivery, propagation (if enabled),
and call-audio announcements are all complete. When a Wi-Fi gateway is configured
but unavailable, delivery can succeed on LoRa while CallAudio fails. The batch
remains pending, so the successful delivery announcement is generated again every
30 seconds. The four-hour periodic interval does not apply to pending retries.

Conversely, `lastAnnounceTxReachedRequiredInterfaces()` returns
`lastTxResult().sent()` rather than tracking completion per configured carrier.
When at least one IP carrier accepts both kinds, another offline carrier can be
forgotten until a later periodic/explicit/on-demand announcement.

Evidence: adapter `3895–3925`, `4105–4112`, `3424–3455`;
`lxmf_announce_scheduler.cpp:67–82`.

**Effect:** A configured-but-offline Wi-Fi gateway can recreate announce spam on
LoRa at a 30-second interval. A different partial-success configuration can leave
newly ready carriers unadvertised.

**Verification:** Native scheduler probe confirmed repeated 30-second retries
under `any_sent=true, all_complete=false`, the state produced by LoRa delivery
success and configured-Wi-Fi CallAudio failure in the current adapter.

**Fix direction:** Track per-interface/generation delivery and issue one bounded
catch-up announce when an eligible carrier becomes ready. Do not restore an
all-carrier retry loop that repeatedly advertises on an already successful carrier.

### F13 — CLI listener retains a two-minute announce default (P2)

**Platform:** `tools/reticulum_lxmf_cli.py listen`.

The listener starts periodic announces using `--announce-interval`, whose default
is still 120 seconds. Changing the device/shared four-hour constant does not
change this Python utility.

Evidence: `tools/reticulum_lxmf_cli.py:216–224`, `261`.

**Effect:** Running the normal listener against a shared/public transport can
reintroduce the behavior reported in #112. Actual throttling depends on the
receiving network's configured controls.

**Fix direction:** Use an hours-scale default and reserve aggressive intervals
for explicit isolated test configuration.

## Compatibility, reliability, and feature-boundary decisions

### G01 — Optional RNS 1.6 network stamps are not implemented

RNS 1.6 adds optional destination-announce stamps, stamped path requests, and
link-request stamp costs. These are distinct from LXMF delivery and propagation
stamps. Current Trail Mate emits unstamped announces, legacy 32-byte path requests,
and ordinary random ephemeral link keys. It does not interpret the destination
stamp extension as protocol metadata.

Evidence: shared `path_request_wire.cpp:7–24`, `reticulum_wire.cpp:1198–1245`,
ESP `sendAnnounce()` and `prepareLinkRequest()`; upstream Identity's extension
parser, Transport's stamp flags and `parse_path_request()`, and Link's stamp checks.

**Assessment:** This is a conditional current-network compatibility gap, not
proof that every RNS 1.6 deployment rejects Trail Mate. Upstream enforcement is
disabled by default. Enforcing transports/destinations require an implementation
or an explicit supported-network/version boundary. Announce extension bytes must
also be separated before application-specific discovery/name interpretation.

### G02 — Linux propagated encryption ignores advertised ratchets

`LinuxReticulumLinks::encodePropagatedText()` always derives encryption from the
recipient's long-term public key. It has no ratchet argument even though the
directory can learn ratchets. ESP's opportunistic encryption has a separate
usable-ratchet selection path.

Evidence: `platform/linux/common/src/chat/linux_reticulum_outgoing.cpp:63–115`;
ESP `encryptForPeer()` at `7430–7510`.

**Assessment:** Long-term-key fallback is permitted when the receiver allows it,
but loses the advertised ratchet's forward-secrecy benefit and fails with
ratchet-enforcing receivers. Track this separately from link encryption, which
already has its own ephemeral exchange.

### G03 — Durable acceptance and transport proof are different contracts

ESP direct packet/link/resource reception can emit proofs after volatile queue
acceptance; `commitIncomingText()` reconciles propagation download commits only.
A storage failure or reboot between queueing and durable commit can therefore
leave the sender with a transport-level success but no retained chat message.
Split resources can be proven before final application-envelope acceptance.
Linux has a stronger pending-commit acknowledgment path.

Evidence: ESP adapter `4530–4560`, `5139–5150`, `6400–6444`, `9828–9854`,
`2383–2405`; `modules/core_chat/src/usecase/chat_service.cpp:800–830`.

**Assessment:** This is a product reliability gap if Delivered promises durable
inbox acceptance. It is **not, by itself, an RNS wire violation**: upstream
`LXMRouter.delivery_packet()` also proves the packet before asynchronous LXMF
processing. Define UI semantics or add an application-level durable receipt;
do not claim a normal RNS proof guarantees disk commit.

### G04 — Explicitly bounded subsets need accurate product claims

- Linux rejects split/metadata resources in the advertisement path and shares
  a 3 MiB ceiling. ESP contains split assembly code but rejects metadata after
  receipt. The user explicitly confirms that ESP32 large-resource reception
  is unsupported; the presence of assembly code does not establish that
  capability. Bounded early rejection and reliable small-resource handling
  are the ESP acceptance requirements.
- The terminal's public-discovery sampling, sleep budgets, and lack of public
  announce rebroadcast are deliberate endpoint policy. `shouldRebroadcastAnnounce()`
  currently returns false. Do not report the dormant rebroadcast helper as an
  active public-network relay bug.
- Native shared-instance service, complete public transport routing, propagation
  server operation, all LXMF attachments/renderers, and cross-application call
  profiles are not established by the current client tests. In particular,
  `service_enabled` is false by default; its RAM-oriented helper path must not be
  advertised as a durable public propagation node without separate acceptance
  tests and storage/stamp/peering work.
- Unverified-source text is an explicit ESP behavior, while Linux requires known
  author material for delivery authentication. A common product policy and any
  later verification upgrade should be specified.
- Browser connect/reconnect announces and simultaneous periodic service announces
  lack a common rate/jitter policy. This is a load-test item, not a demonstrated
  inevitable rate-limit incident. Python directory service steady-state timers
  are already hours-scale; the geocaching service also coalesces dirty updates.

### G05 — Conformance evidence does not cover the complete runtime

The supported-subset golden fixture is documented as exploratory/self-generated.
CI does contain independent RNS 1.5.4 IFAC/resource checks, so it would be incorrect
to say there is no independent comparison at all. Those checks do not establish
stamped LXMF envelope verification, current network stamp compatibility, receipt
admission, group encryption, all supported field combinations, or long-lived
session behavior.

The GitNexus index was 69 commits stale. A requested refresh using
`node .gitnexus/run.cjs analyze --index-only` failed with repeated parser worker
timeouts and process exit code 1; no matching refresh processes remained.
The old index was used only for navigation attempts; findings were verified
against current source. No call-graph completeness claim is made.

## Validation performed

Temporary native probes compiled current production helper sources with GNU C++
9.2 in Debug mode. The admission probe compiled the exact current
`shouldProcessWifiIngressPacket()` body against controlled collaborators.
No firmware build, flash upload, radio transmission, or external message was sent.

Three native targets completed with process exit code 0:

1. `rns_audit_probe`: six behavioral defect scenarios.
2. `wifi_admission_probe`: one actual ingress-gate defect scenario.
3. Existing `test_lxmf_announce_scheduler.cpp`: four-hour production default,
   retry, anonymity, and millisecond-wraparound baseline.

Observed defect-probe output:

```text
CONFIRMED: parsed stamped LXMF has a different message hash from upstream's four-field signing domain
CONFIRMED: valid-clock announce followed by reboot uptime announce is stale
CONFIRMED: per-segment 2 MiB + 2 MiB produces 4194304 bytes above 3145728-byte resource ceiling
CONFIRMED: capacity eviction removes an active link while retaining a closed link
CONFIRMED: final cull silently removes a currently active, non-stale link after ten minutes
CONFIRMED: incomplete announce batch retries after 30 seconds despite the four-hour periodic interval
CONFIRMED: actual Wi-Fi admission gate rejects a direct-message proof with no reverse route or ping receipt
```

These probes assert the observed defects; their passing result is evidence of
the defects, not a claim that protocol conformance passed.

Additional checks completed successfully:

- `scripts/check_esp_stack_hygiene.py`
- `tests/reticulum_conformance/check_scope_guard.py`

No live upstream node or physical device was used. Remaining acceptance work
should include independently generated signed/stamped envelopes, Sideband text
with tickets/telemetry, ordinary proofs through TCP and Auto admission, LoRa-only
unknown-destination discovery, reboot without UTC, group-key interoperability,
resource memory pressure, and links/calls lasting beyond ten minutes.

## Recommended implementation sequence

1. Protect group confidentiality and fix canonical LXMF signing/hash behavior.
2. Restore proof admission and generic LoRa path discovery; honor recipient stamps.
3. Bound resource assembly and unify live-session admission/closure behavior.
4. Correct protocol timebase and incoming-interface-scoped path responses.
5. Align Linux ordinary-field handling and per-interface announcement recovery;
   update the CLI default.
6. Decide the current RNS stamp/ratchet support boundary and durable-delivery UI
   semantics, then expand independent upstream interoperability coverage.

Before implementing any item, recover the index, run the repository-required
symbol-level upstream impact analysis, and report the caller/process blast radius
and risk. This audit makes no production edits or commits.
