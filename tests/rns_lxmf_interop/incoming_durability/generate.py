"""Build a complete actual direct receive/commit probe on explicit host ports.

Only the fixture declaration/environment is extended. Production method bodies
are extracted intact, never replaced by an idealised control-flow branch.
"""
import hashlib
import json
from pathlib import Path
import re
import sys

root, build, peer_build = map(Path, sys.argv[1:])
fixture = root / 'tests/rns_lxmf_interop/esp_peer_interop'
manifest_path = build / 'generation_manifest.json'
manifest = json.loads((peer_build / 'generation_manifest.json').read_text(encoding='utf-8'))
for name in ('envelope_actual.inc', 'ingestor_decl.inc', 'ingestor_actual.inc'):
    contents = (peer_build / name).read_bytes()
    assert hashlib.sha256(contents).hexdigest() == manifest['generated_files_sha256'][name], name
    (build / name).write_bytes(contents)
manifest['peer_generation_directory'] = peer_build.as_posix()
adapter_path = 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp'
identity_path = 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_identity.cpp'
fragments = [
    (adapter_path, 'bool packetContextUsesRawLinkPayload(', 'size_t resourceHashmapSegmentCapacity('),
    (adapter_path, 'size_t resourceHashmapSegmentCapacity(', 'void* bzip2PsramAlloc('),
    (adapter_path, 'bool fullHashJoined(', 'bool unpackRnsLxmfEnvelope('),
    (adapter_path, 'bool LxmfAdapter::handleDataPacket(', 'bool LxmfAdapter::handleProofPacket('),
    (adapter_path, 'bool LxmfAdapter::handleLinkDataPacket(', 'bool LxmfAdapter::handleLinkProofPacket('),
    (adapter_path, 'bool LxmfAdapter::sendProofForPacket(', 'bool LxmfAdapter::sendPathRequest('),
    (adapter_path, 'bool LxmfAdapter::sendLinkPacketProof(', 'bool LxmfAdapter::sendLinkResponse('),
    (adapter_path, 'void LxmfAdapter::closeLinkSession(', 'void LxmfAdapter::flushDeferredLinkPayloads('),
    (adapter_path, 'bool LxmfAdapter::acceptVerifiedEnvelope(', 'bool LxmfAdapter::acceptVerifiedEnvelopeForDestination('),
    (adapter_path, 'void LxmfAdapter::commitIncomingText(', 'bool LxmfAdapter::sendAppData('),
    (adapter_path, 'bool LxmfAdapter::sendPropagationSyncRequest(', 'bool LxmfAdapter::respondToSidebandTelemetryRequest('),
    (adapter_path, 'bool LxmfAdapter::acceptPropagatedDelivery(', 'bool LxmfAdapter::sendForwardPlan('),
    (adapter_path, 'bool LxmfAdapter::isLocalDestinationHash(', 'uint16_t LxmfAdapter::linkMduForMtu('),
    (identity_path, 'bool LxmfIdentity::deriveSharedSecret(', 'bool LxmfIdentity::loadFromPrefs('),
]
actual = ''
for name, first, last in fragments:
    source = (root / name).read_text(encoding='utf-8')
    assert source.count(first) == (2 if first == 'void LxmfAdapter::commitIncomingText(' else 1), first
    start = source.index(first)
    body = source[start:source.index(last, start)]
    if first == 'bool LxmfAdapter::sendPropagationSyncRequest(':
        # The production ESP PN method reads ESP-owned resource response fields.
        # Keep its complete body unchanged and outside the non-ESP host target.
        actual += '#if defined(ESP_PLATFORM)\n' + body + '\n#endif\n'
    else:
        actual += body + '\n'
    manifest['extracted_fragments'].append(dict(source=name, first=first, last=last,
        sha256=hashlib.sha256(body.encode()).hexdigest()))
(build / 'incoming_actual.inc').write_text(actual, encoding='utf-8')
resource_source = (root / adapter_path).read_text(encoding='utf-8')
resource_constants = '\n'.join(re.findall(r'constexpr (?:uint(?:8|32)_t|size_t) kResource(?:Flag\w+|WindowSize|TransferTtlMs|DataPrefixLen|MapHashLen) = [^;]+;', resource_source)) + '\n'
resource_actual = ''
for first, last in (
    ('bool LxmfAdapter::handleLinkResourceAdvertisement(', 'bool LxmfAdapter::handleLinkResourceRequest('),
    ('bool LxmfAdapter::handleLinkResourceHashmapUpdate(', 'bool LxmfAdapter::handleLinkResourceProof('),
):
    start = resource_source.index(first)
    body = resource_source[start:resource_source.index(last, start)]
    resource_actual += body + '\n'
    manifest['extracted_fragments'].append(dict(source=adapter_path, first=first, last=last,
        sha256=hashlib.sha256(body.encode()).hexdigest()))
(build / 'incoming_resource_actual.inc').write_text(resource_actual, encoding='utf-8')

declaration = (fixture / 'envelope.cpp').read_text(encoding='utf-8').split('#include "envelope_actual.inc"')[0]
declaration = '#include "chat/infra/lxmf/lxmf_incoming_receipts.h"\n#include "chat/infra/lxmf/lxmf_delivery_view.h"\n#include "chat/infra/lxmf/lxmf_signature_view.h"\n#include "chat/infra/lxmf/lxmf_consumer_scope.h"\n' + declaration
declaration = '#include "chat/infra/lxmf/lxmf_resource_wire.h"\n' + declaration
declaration = '#include "chat/infra/lxmf/lxmf_propagation_runtime.h"\n#include "chat/infra/lxmf/lxmf_propagation_sync.h"\n#include "chat/infra/lxmf/lxmf_propagation_service_runtime.h"\n' + declaration
declaration = '#if defined(G03_RESOURCE_ENTRY)\n#include "resource_environment.h"\n#include "chat/infra/lxmf/lxmf_resource_admission.h"\n#include "chat/infra/lxmf/lxmf_resource_receive.h"\n#endif\n' + declaration
def extend_once(old, new):
    global declaration
    assert declaration.count(old) == 1, old
    declaration = declaration.replace(old, new, 1)

client_header_name = 'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/lxmf/lxmf_propagation_client.h'
client_source_name = 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_propagation_client.cpp'
client_header = (root / client_header_name).read_text(encoding='utf-8')
client_source = (root / client_source_name).read_text(encoding='utf-8')
client_decl = client_header[client_header.index('struct PropagationActivePeerSelection'):client_header.rindex('} // namespace')]
client_decl = re.sub(r'#if !defined\(TRAIL_MATE_RETICULUM_PARSE_ONLY\).*?#endif', '', client_decl, flags=re.S)
(build / 'incoming_pn_client_decl.inc').write_text('namespace runtime {\n' + client_decl + '\n}\n', encoding='utf-8')
client_actual = 'namespace runtime {\n'
for first, last in [('PropagationRuntime& PropagationClient::state()', 'PropagationActivePeerSelection PropagationClient::selectActivePeer('),
                    ('bool PropagationClient::syncDue(', 'void PropagationClient::cull(')]:
    start = client_source.index(first)
    body = client_source[start:client_source.index(last, start)]
    client_actual += body + '\n'
    manifest['extracted_fragments'].append(dict(source=client_source_name, first=first, last=last,
        sha256=hashlib.sha256(body.encode()).hexdigest()))
client_actual += '}\n'
(build / 'incoming_pn_client_actual.inc').write_text(client_actual, encoding='utf-8')
extend_once('#include "ingestor_decl.inc"', '#include "ingestor_decl.inc"\n#include "incoming_pn_client_decl.inc"')
extend_once('constexpr uint32_t kPathRequestMinIntervalMs',
    'constexpr uint32_t kLinkRequestTtlMs = 30000;\nconstexpr uint32_t kPropagationTransferLimitKb = 64;\n'
    'using runtime::LinkPendingRequest;\nusing runtime::PropagationSyncStage;\nconstexpr uint32_t kPathRequestMinIntervalMs')
extend_once('struct QuietSerial\n{', 'struct QuietSerial\n{\n    void println(const char*) {}')

extend_once('std::array<uint8_t, 32> enc_pub_{}, sig_pub_{};',
    'std::array<uint8_t, 32> enc_pub_{}, sig_pub_{}, enc_priv_{};\n'
    '    std::array<uint8_t, 16> identity_hash_{};\n'
    '    bool deriveSharedSecret(const uint8_t*, uint8_t*) const;\n'
    '    const uint8_t* identityHash() const { return identity_hash_.data(); }')
extend_once('Curve25519::dh1(enc_pub_.data(), private_enc.data());',
    'Curve25519::dh1(enc_pub_.data(), private_enc.data());\n        enc_priv_ = private_enc;')
extend_once('reticulum::fullHash(combined, sizeof(combined), hash);',
    'reticulum::fullHash(combined, sizeof(combined), hash);\n'
    '        std::memcpy(identity_hash_.data(), hash, 16);')
extend_once('uint8_t path_request_packet[500]{},', 'uint8_t proof_packet[500]{}, path_request_packet[500]{},')
extend_once('uint8_t*, bool*, LinkSession*);', 'uint8_t* = nullptr, bool* = nullptr, LinkSession* = nullptr);')
extend_once('bool runtimeStarted(const LinkSession&) { return false; }',
    'bool runtimeStarted(const LinkSession&) { return false; }\n'
    '        reticulum::lxst::call::Phase phase(const LinkSession&) const { throw std::runtime_error("unexpected call phase"); }')
extend_once('void sent(MessageId) { ++sent_count; }',
    'void sent(MessageId) { ++sent_count; }\n'
    '        void failed(MessageId) { throw std::runtime_error("unexpected outgoing failure"); }')
extend_once('void logNomadLinkProofEvent(Args...) {}', 'void logNomadLinkProofEvent(Args&&...) {}')
extend_once('bool queueOutgoingResource(Args...)', 'bool queueOutgoingResource(Args&&...)')
extend_once('std::vector<std::vector<uint8_t>> frames;',
    'std::vector<std::vector<uint8_t>> frames;\n        bool fail_send = false;')
extend_once('if (id != 1) return false;', 'if (id != 1 || fail_send) return false;')
extend_once('void mark_link_active(const uint8_t*) { throw std::runtime_error("unexpected call activation"); }',
    'void mark_link_active(const uint8_t*) { throw std::runtime_error("unexpected call activation"); }\n'
    'void notify_link_closed(const uint8_t*) { throw std::runtime_error("unexpected call close"); }')
extend_once('reticulum::lxst::call::Phase phase(const LinkSession&) const { throw std::runtime_error("unexpected call phase"); }',
    'reticulum::lxst::call::Phase phase(const LinkSession&) const { throw std::runtime_error("unexpected call phase"); }\n'
    '        bool dispatch(LinkSession&, reticulum::lxst::call::Event, uint32_t, void*) { throw std::runtime_error("unexpected call dispatch"); }')
extension = (Path(__file__).with_name('ports.inc')).read_text(encoding='utf-8')
# Inject before the adapter class terminator, not into any production body.
position = declaration.rindex('\n};')
declaration = declaration[:position] + '\n' + extension + declaration[position:]
declaration += '\n' + resource_constants + '\n#include "envelope_actual.inc"\n#include "ingestor_actual.inc"\n#include "incoming_pn_client_actual.inc"\n#include "incoming_actual.inc"\n#if defined(G03_RESOURCE_ENTRY)\n#include "incoming_resource_actual.inc"\n#endif\n} // namespace chat::lxmf\n'
(build / 'incoming_fixture.inc').write_text(declaration, encoding='utf-8')
names = [p.relative_to(root).as_posix() for p in Path(__file__).parent.iterdir()
         if p.is_file() and (p.suffix != '.py' or p.name == 'generate.py')]
names += ['modules/core_chat/include/chat/infra/lxmf/lxmf_incoming_receipts.h']
names += [client_header_name, client_source_name,
          'modules/core_chat/src/infra/lxmf/lxmf_propagation_runtime.cpp',
          'modules/core_chat/src/infra/lxmf/lxmf_propagation_sync.cpp']
names += ['modules/core_chat/src/infra/lxmf/lxmf_propagation_service_runtime.cpp']
names += ['tests/rns_lxmf_interop/resource_admission/esp_heap_caps.h']
names += ['modules/core_chat/src/usecase/chat_service.cpp', 'modules/core_chat/src/domain/chat_model.cpp',
          'modules/core_chat/src/delivery/chat_message_ledger.cpp',
          'modules/core_chat/src/delivery/chat_outbox_service.cpp',
          'modules/core_chat/src/delivery/chat_delivery_message_projection.cpp',
          'modules/core_chat/src/delivery/chat_delivery_send_result_projection.cpp',
          'modules/core_chat/src/delivery/chat_delivery_event_projector.cpp',
          'modules/core_chat/src/delivery/chat_delivery_read_model.cpp',
          'modules/core_chat/src/read/chat_read_state_ledger.cpp',
          'modules/core_chat/src/infra/mesh_protocol_utils.cpp',
          'modules/core_chat/src/infra/store/ram_store.cpp',
          'modules/core_chat/src/infra/reticulum/lxst_call_state_machine.cpp',
          'modules/core_chat/src/infra/lxmf/lxmf_payload_view.cpp',
          'modules/core_chat/src/infra/lxmf/lxmf_delivery_view.cpp',
          'modules/core_chat/src/infra/lxmf/lxmf_resource_wire.cpp',
          'modules/core_sys/src/sys/clock.cpp',
          'platform/linux/common/src/chat/linux_sqlite_chat_store.cpp',
          'platform/linux/common/src/platform/linux/runtime_paths.cpp']
pending = [root / name for name in names]
seen = set()
include_roots = [root / name for name in ('modules/core_chat/include', 'modules/core_sys/include',
                                         'platform/linux/common/include')]
while pending:
    path = pending.pop().resolve()
    if path in seen:
        continue
    seen.add(path)
    names.append(path.relative_to(root.resolve()).as_posix())
    for include in re.findall(r'^\s*#\s*include\s*[<"]([^">]+)[">]', path.read_text(encoding='utf-8'), re.MULTILINE):
        for directory in (path.parent, *include_roots):
            candidate = directory / include
            if candidate.is_file():
                pending.append(candidate)
                break
for name in names:
    manifest['source_sha256'][name] = hashlib.sha256((root / name).read_bytes()).hexdigest()
for name in ('incoming_actual.inc', 'incoming_fixture.inc', 'incoming_resource_actual.inc',
             'incoming_pn_client_decl.inc', 'incoming_pn_client_actual.inc'):
    manifest['generated_files_sha256'][name] = hashlib.sha256((build / name).read_bytes()).hexdigest()
assert all(hashlib.sha256((root / name).read_bytes()).hexdigest() == value
           for name, value in manifest['source_sha256'].items()), 'Sources changed during extraction'
(build / 'source_dependencies.cmake').write_text('set(ESP_PEER_INPUTS\n' + ''.join(
    f'  "{(root / name).as_posix()}"\n' for name in manifest['source_sha256']) + ')\n', encoding='utf-8')
manifest['environment_ports'] = ['OpenSSL X25519', 'deterministic fixture identity/time',
    'carrier frame capture', 'delivery-only local destination resolver',
    'actual propagation client/state and ordinary standard get/haves sender', 'unrelated propagation handlers throw']
manifest_path.write_text(json.dumps(manifest, indent=2), encoding='utf-8')
