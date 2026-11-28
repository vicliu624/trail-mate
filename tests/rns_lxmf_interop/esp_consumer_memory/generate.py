"""Reuse read-only peer environment ports; retain complete production bodies."""
import hashlib
import json
import os
from pathlib import Path
import re
import sys

root, build, peer = map(Path, sys.argv[1:])
source = root / 'tests/rns_lxmf_interop/esp_peer_interop/envelope.cpp'
original = source.read_text(encoding='utf-8')
prefix = original.split('static std::vector<uint8_t> bytes(', 1)[0]
# This consumer target already links lxmf_propagation_runtime.cpp. The peer's
# extracted cancellation helper would define that same production symbol twice.
receipt_runtime_include = '#include "receipt_runtime_actual.inc"'
assert prefix.count(receipt_runtime_include) == 1
prefix = prefix.replace(receipt_runtime_include, '', 1)
# Transport proof ownership is independently exercised by G03. These entry
# tests deliberately call accept without a receipt descriptor. Abort if that
# explicit environment boundary is accidentally crossed; never forge reserve.
receipt_ports = '''
    const runtime::IncomingReceiptTransport* active_incoming_receipt_ = nullptr;
    bool* active_incoming_receipt_failed_ = nullptr;
    runtime::IncomingReceiptLedger<24> incoming_receipts_;
    runtime::IncomingReceiptLedger<24>::Reservation reserveIncomingReceipt(
        const MeshIncomingText&, const uint8_t*, const uint8_t*, runtime::LinkSession*) { std::abort(); }
    void releaseIncomingReceipt(const runtime::IncomingReceipt&) { std::abort(); }
'''
marker = 'class LxmfAdapter\n{\n  public:\n'
assert prefix.count(marker) == 1
assert prefix.count('runtime::IncomingReceiptLedger<24> incoming_receipts_;') == 1
# The current peer already owns this receipt seam and its actual methods.
client_header_name = 'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/lxmf/lxmf_propagation_client.h'
client_source_name = 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_propagation_client.cpp'
client_header = (root / client_header_name).read_text(encoding='utf-8')
client_source = (root / client_source_name).read_text(encoding='utf-8')
client_decl = client_header[client_header.index('struct PropagationActivePeerSelection'):client_header.rindex('} // namespace')]
# Only unused stamp declarations are outside this receive environment.
client_decl = re.sub(r'#if !defined\(TRAIL_MATE_RETICULUM_PARSE_ONLY\).*?#endif', '', client_decl, flags=re.S)
(build / 'consumer_pn_client_decl.inc').write_text('namespace runtime {\n' + client_decl + '\n}\n', encoding='utf-8')
client_fragments = []
for first, last in [('PropagationRuntime& PropagationClient::state()', 'PropagationActivePeerSelection PropagationClient::selectActivePeer('),
                    ('bool PropagationClient::syncDue(', 'void PropagationClient::cull(')]:
    start = client_source.index(first)
    client_fragments.append(client_source[start:client_source.index(last, start)])
client_actual = 'namespace runtime {\n' + '\n'.join(client_fragments) + '\n}\n'
(build / 'consumer_pn_client_actual.inc').write_text(client_actual, encoding='utf-8')
prefix = prefix.replace('#include "ingestor_decl.inc"', '#include "ingestor_decl.inc"\n#include "consumer_pn_client_decl.inc"', 1)
pn_ports = '''
    runtime::PropagationClient propagation_client_;
    unsigned deletion_requests = 0;
    bool sendPropagationSyncRequest(runtime::LinkSession&, runtime::PropagationSyncStage,
        const runtime::PropagationIdList*, const runtime::PropagationHaveList* haves, bool)
        { if (haves) deletion_requests += haves->size(); return true; }
    void localDestinationHash(runtime::LocalDestinationKind, uint8_t* output)
        { std::memcpy(output, identity_.destinationHash(), 16); }
    void processPropagationSyncResponse(runtime::LinkSession&);
    bool acceptPropagatedDelivery(const uint8_t*, size_t, uint8_t* = nullptr, bool* = nullptr,
        runtime::ConsumerAdmissionScope* = nullptr);
'''
stub_start = prefix.index('    struct\n    {\n        runtime::PropagationRuntime& state()')
stub_end = prefix.index('    } propagation_client_;', stub_start) + len('    } propagation_client_;')
prefix = (prefix[:stub_start] + '#if defined(G04_DIRECT_ONLY)\n' + prefix[stub_start:stub_end] +
          '\n#endif\n' + prefix[stub_end:])
prefix = prefix.replace(marker, marker + '#if !defined(G04_DIRECT_ONLY)\n' + pn_ports + '\n#endif\n', 1)
identity_marker = '    bool isReady() const { return true; }'
identity_ports = '''
    std::array<uint8_t, 32> fixture_enc_private{}, fixture_identity_hash{};
    bool deriveSharedSecret(const uint8_t* peer, uint8_t* output) const
    {
        std::memcpy(output, peer, 32);
        return Curve25519::dh2(output, fixture_enc_private.data());
    }
'''
prefix = prefix.replace(identity_marker, identity_ports + identity_marker, 1)
prefix = prefix.replace('Curve25519::dh1(enc_pub_.data(), private_enc.data());',
    'Curve25519::dh1(enc_pub_.data(), private_enc.data());\n        fixture_enc_private = private_enc;', 1)
prefix = prefix.replace('reticulum::fullHash(combined, sizeof(combined), hash);',
    'reticulum::fullHash(combined, sizeof(combined), hash);\n        std::memcpy(fixture_identity_hash.data(), hash, 32);', 1)
adapter_name = 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp'
adapter_source = (root / adapter_name).read_text(encoding='utf-8')
pn_fragments, pn_ranges = [], []
for first, last in [('void LxmfAdapter::processPropagationSyncResponse(', 'bool LxmfAdapter::respondToSidebandTelemetryRequest('),
                    ('bool LxmfAdapter::acceptPropagatedDelivery(', 'bool LxmfAdapter::sendForwardPlan(')]:
    start = adapter_source.index(first)
    fragment = adapter_source[start:adapter_source.index(last, start)]
    pn_fragments.append(fragment)
    pn_ranges.append({'source': adapter_name, 'first': first, 'last': last,
                      'sha256': hashlib.sha256(fragment.encode()).hexdigest()})
(build / 'consumer_pn_actual.inc').write_text('\n'.join(pn_fragments), encoding='utf-8')
envelope = (peer / 'envelope_actual.inc').read_text(encoding='utf-8')
excluded_egress = ('ensureOutboundLinkSession', 'prepareLinkRequest', 'sendLinkRequest',
    'flushDeferredLinkPayloads', 'dispatchLxmfPayload', 'sendTextDetailed',
    'sendTextToResolvedPeer', 'sendTextToReticulumDestination')
excluded = []
for name in excluded_egress:
    match = re.search(r'^.*LxmfAdapter::' + name + r'\(', envelope, re.M)
    assert match, name
    brace = envelope.index('\n{', match.end())
    end = envelope.index('\n}', brace + 2) + 2
    excluded.append({'name': name, 'sha256': hashlib.sha256(envelope[match.start():end].encode()).hexdigest()})
    if name == 'sendTextToResolvedPeer':
        envelope = envelope[:match.start()] + envelope[end:]
    else:
        envelope = envelope[:brace] + '\n{ std::abort(); }' + envelope[end:]
direct_ranges = []
for first, last in (
    ('bool LxmfAdapter::networkStampContextCurrent() const', 'void LxmfAdapter::cancelNetworkLinkPreparation('),
    ('void LxmfAdapter::observeVerifiedDeliveryTicket(', 'bool LxmfAdapter::dispatchLxmfPayload(')):
    start = adapter_source.index(first)
    body = adapter_source[start:adapter_source.index(last, start)]
    envelope += '\n' + body
    direct_ranges.append({'source': adapter_name, 'first': first, 'last': last,
                          'sha256': hashlib.sha256(body.encode()).hexdigest()})
direct_ports = '''
    uint8_t active_ingress_interface_id_ = 1;
    reticulum::NetworkStampEgress network_stamp_egress_;
    uint64_t network_config_generation_ = 1, network_stamp_transport_generation_ = 1;
    bool networkStampContextCurrent() const;
    struct ExcludedTicketProvider final : ILxmfTicketProvider
    {
        LxmfTicketAdmission remember(const LxmfDeliveryTicket&, LxmfTicketRequestBinding) override { std::abort(); }
        LxmfTicketAdmission recall(const LxmfTicketKey&, LxmfTicketRequestBinding) override { std::abort(); }
        bool takeResult(LxmfTicketResult&) override { std::abort(); }
        bool advanceGeneration(uint64_t) override { std::abort(); }
    } excluded_ticket_provider_;
    DeliveryTicketCoordinator delivery_tickets_{excluded_ticket_provider_};
    LxmfDeliveryTicket delivery_observed_ticket_;
    void observeVerifiedDeliveryTicket(const runtime::PeerInfo&, const EnvelopeView&);
'''
prefix = prefix.replace(marker, marker + direct_ports, 1)
constructor = '    LxmfAdapter()\n    {'
assert prefix.count(constructor) == 1
prefix = prefix.replace(constructor, constructor + '''
        reticulum::NetworkStampJobBinding binding;
        binding.identity_generation = identity_.authorGeneration();
        binding.owner_generation = network_stamp_transport_generation_;
        binding.policy_generation = network_config_generation_;
        std::memcpy(binding.owner, identity_.identityHash(), 16);
        network_stamp_egress_.bind(binding);
''', 1)
scratch = 'uint8_t path_request_packet[500]{},'
assert prefix.count(scratch) == 1
prefix = prefix.replace(scratch, 'uint8_t announce_tx_signed[64]{}, announce_tx_payload[64]{}, path_request_packet[500]{},', 1)
status_marker = 'namespace platform::ui::reticulum_network_config\n{'
assert prefix.count(status_marker) == 1
prefix = prefix.replace(status_marker, status_marker + '''
Status status() { Status value{}; value.valid = true; value.generation = 1; return value; }
''', 1)
(build / 'consumer_envelope_actual.inc').write_text(envelope, encoding='utf-8')
prefix = prefix.replace('#include "envelope_actual.inc"', '#include "consumer_envelope_actual.inc"', 1)
prefix = prefix.replace('#include "consumer_envelope_actual.inc"',
    '#include "consumer_envelope_actual.inc"\n#if !defined(G04_DIRECT_ONLY)\n#include "consumer_pn_client_actual.inc"\n#include "consumer_pn_actual.inc"\n#endif', 1)
capture = 'frames.emplace_back(data, data + size);'
assert prefix.count(capture) == 1
prefix = prefix.replace(capture, '''const bool previous = injection::active;
            injection::active = false;
            frames.emplace_back(data, data + size);
            injection::active = previous;''', 1)
prefix = prefix.replace('(Args...)', '(Args&&...)')
prefix = prefix.replace('struct QuietSerial\n{',
    'struct QuietSerial\n{\n    void println(const char*) {}', 1)
# Only the fixture's explicit environmental failure ports use exceptions.
# Production fragments are included afterwards, byte-for-byte and unmodified.
prefix, count = re.subn(r'throw std::runtime_error\("[^"\n]*"\)', 'std::abort()', prefix)
assert count > 0 and 'throw ' not in prefix
prefix = '''#include <cstdlib>
#include "chat/infra/lxmf/lxmf_incoming_receipts.h"
#include "chat/infra/lxmf/lxmf_propagation_runtime.h"
#include "chat/infra/lxmf/lxmf_propagation_service_runtime.h"
#include "chat/infra/lxmf/lxmf_propagation_sync.h"
#include "chat/infra/reticulum/network_stamp_egress.h"
#include "chat/infra/lxmf/lxmf_delivery_ticket_fields.h"
#include "chat/infra/lxmf/lxmf_ticket_coordinator.h"
''' + prefix
prefix = prefix.replace('constexpr uint32_t kPathRequestMinIntervalMs',
    'constexpr uint32_t kLinkRequestTtlMs = 30000;\nconstexpr size_t kMaxPropagationTransients = 64;\nusing runtime::LinkPendingRequest;\nusing runtime::PropagationSyncStage;\nconstexpr uint32_t kPathRequestMinIntervalMs', 1)
(build / 'consumer_environment.inc').write_text(prefix, encoding='utf-8')
manifest = json.loads((peer / 'generation_manifest.json').read_text(encoding='utf-8'))
names = set(manifest['source_sha256'])
names.update(['modules/core_chat/include/chat/infra/reticulum/network_stamp_egress.h',
    'modules/core_chat/include/chat/infra/lxmf/lxmf_delivery_ticket_fields.h',
    'modules/core_chat/include/chat/infra/lxmf/lxmf_ticket_coordinator.h',
    'modules/core_chat/include/chat/ports/i_lxmf_ticket_provider.h'])
names.update([client_header_name, client_source_name,
              'modules/core_chat/src/infra/lxmf/lxmf_propagation_runtime.cpp',
              'modules/core_chat/src/infra/lxmf/lxmf_propagation_sync.cpp'])
names.update(p.relative_to(root).as_posix() for p in (root / 'tests/rns_lxmf_interop/esp_consumer_memory').iterdir() if p.is_file())
names.update(['tests/rns_lxmf_interop/reference_esp_consumer_memory.py',
              'modules/core_chat/include/chat/infra/lxmf/lxmf_envelope_view.h',
              'modules/core_chat/include/chat/infra/lxmf/lxmf_payload_view.h',
              'modules/core_chat/include/chat/infra/lxmf/lxmf_consumer_storage.h',
              'modules/core_chat/include/chat/infra/lxmf/lxmf_delivery_view.h',
              'modules/core_chat/include/chat/infra/lxmf/lxmf_signature_view.h',
              'modules/core_chat/include/chat/infra/lxmf/lxmf_consumer_scope.h',
              'modules/core_chat/src/infra/lxmf/lxmf_delivery_view.cpp',
              'modules/core_chat/src/infra/lxmf/lxmf_payload_view.cpp'])
manifest['source_sha256'] = {name: hashlib.sha256((root / name).read_bytes()).hexdigest()
                             for name in sorted(names) if (root / name).is_file()}
manifest['generated_files_sha256'] = {'consumer_environment.inc': hashlib.sha256(prefix.encode()).hexdigest(),
    **{Path(os.path.relpath(peer / name, build)).as_posix(): value
       for name, value in manifest['generated_files_sha256'].items()}}
for name in ('consumer_envelope_actual.inc', 'consumer_pn_client_decl.inc', 'consumer_pn_client_actual.inc', 'consumer_pn_actual.inc'):
    manifest['generated_files_sha256'][name] = hashlib.sha256((build / name).read_bytes()).hexdigest()
manifest['extracted_fragments'] += pn_ranges
manifest['extracted_fragments'] += direct_ranges
manifest['consumer_excluded_egress_ports'] = excluded
manifest['consumer_direct_path_owner'] = 'Actual sendPathRequest/sendPathRequestForDestination/context and NetworkStampEgress; fixed valid host policy/identity/transport generation; no scheduler/carrier-emission claim'
manifest['consumer_receipt_runtime_owner'] = 'cancelPropagationDelivery is supplied once by the linked production lxmf_propagation_runtime.cpp; inherited peer extraction is not included'
manifest['environment_ports'] = {'source': str(source.relative_to(root)), 'abort_ports': count,
    'production_fragments_unchanged': True, 'receipt_descriptor': 'absent; fail if reserve/release port is crossed',
    'packet_capture': 'Host frames vector allocations excluded; actual send/routing and pending path production code remain instrumented.',
    'allocation_injection': 'C++ new/nothrow plus link-wrapped malloc/free, including PsramAllocator host path'}
(build / 'generation_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
