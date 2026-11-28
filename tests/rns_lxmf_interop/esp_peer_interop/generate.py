"""Extract complete production methods without altering their control flow."""
import hashlib
import json
from pathlib import Path
import re
import sys

root, build = map(Path, sys.argv[1:])
names = [
    'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp',
    'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_identity.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_peer_directory.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_propagation_runtime.cpp',
]
contents = [(root / name).read_text(encoding='utf-8') for name in names]
fragments = [
    (0, 'bool peerHasUsableRatchet(', 'bool hashesEqual('),
    (0, 'void buildLinkSignallingBytes(', '\n} // namespace\n\nLxmfAdapter::LxmfAdapter('),
    (0, 'bool hashesEqual(', 'bool fullHashJoined('),
    (0, 'bool unpackRnsLxmfEnvelope(', 'void copyHash('),
    (0, 'void copyHash(', 'MeshPeerSource meshPeerSourceFromDirectorySource('),
    (0, 'bool LxmfAdapter::acceptVerifiedEnvelopeForDestination(', 'const ReticulumGroupDestinationConfig* LxmfAdapter::findConfiguredGroupDestination('),
    (0, 'void LxmfAdapter::releaseIncomingReceipt(', 'bool LxmfAdapter::incomingCustodyCurrent('),
    (0, 'runtime::IncomingReceiptLedger<24>::Reservation LxmfAdapter::reserveIncomingReceipt(', 'bool LxmfAdapter::acceptEnvelopeWithReceipt('),
    (0, 'uint32_t LxmfAdapter::messageIdFromHash(', 'void LxmfAdapter::pathRequestDestinationHash('),
    (0, 'LxmfAdapter::PeerInfo* LxmfAdapter::findOrLoadPeerByDestinationHash(', 'MeshActionResult LxmfAdapter::persistPeerAddressNow('),
    (0, 'bool LxmfAdapter::sendPathRequest(PeerInfo&', 'bool LxmfAdapter::shouldRequestPath('),
    (0, 'bool LxmfAdapter::shouldRequestPath(', 'LxmfAdapter::LinkSession* LxmfAdapter::ensureOutboundLinkSession('),
    (0, 'LxmfAdapter::LinkSession* LxmfAdapter::ensureOutboundLinkSession(', 'bool LxmfAdapter::buildSignedMessagePacket('),
    (0, 'bool LxmfAdapter::generateLinkSigningKey(', 'bool LxmfAdapter::sendNomadPageRequestPacket('),
    (0, 'uint16_t LxmfAdapter::linkMduForMtu(', 'bool LxmfAdapter::generateLinkSigningKey('),
    (0, 'bool LxmfAdapter::sendLinkRtt(', 'bool LxmfAdapter::sendLinkKeepalive('),
    (0, 'bool LxmfAdapter::sendLinkIdentify(', 'bool LxmfAdapter::sendLinkPacketProof('),
    (0, 'void LxmfAdapter::flushDeferredLinkPayloads(', 'LxmfAdapter::LinkSession* LxmfAdapter::findLinkSession('),
    (0, 'bool LxmfAdapter::handleLinkProofPacket(', 'bool LxmfAdapter::handleLinkResourceAdvertisement('),
    (0, 'bool LxmfAdapter::dispatchLxmfPayload(', 'const LxmfAdapter::PropagationPeerState*'),
    (0, 'MeshSendResult LxmfAdapter::sendTextDetailed(', 'bool LxmfAdapter::pollIncomingText('),
    (0, 'const ReticulumGroupDestinationConfig* LxmfAdapter::findConfiguredGroupDestination(', 'LxmfAdapter::PeerInfo* LxmfAdapter::findOrLoadPeerByDestinationHash('),
    (0, 'bool LxmfAdapter::routeAndSendPacket(', 'bool LxmfAdapter::sendCachedAnnounceResponse('),
    (0, 'bool LxmfAdapter::buildSignedMessagePacket(', 'bool LxmfAdapter::buildGroupMessagePacket('),
    (0, 'bool LxmfAdapter::buildGroupMessagePacket(', 'bool LxmfAdapter::encryptForPeer('),
    (0, 'bool LxmfAdapter::encryptForPeer(', 'bool LxmfAdapter::routeAndSendPacket('),
    (1, 'bool LxmfIdentity::sign(', 'bool LxmfIdentity::verify('),
    (1, 'void LxmfIdentity::combinedPublicKey(', 'bool LxmfIdentity::sign('),
    (1, 'bool LxmfIdentity::verify(', 'bool LxmfIdentity::deriveSharedSecret('),
]
text = ''
extracted = []
for index, first, last in fragments:
    source = contents[index]
    assert source.count(first) == 1, f'Ambiguous production boundary: {first}'
    start = source.index(first)
    fragment = source[start:source.index(last, start)]
    extracted.append({'source': names[index], 'first': first, 'last': last,
                      'sha256': hashlib.sha256(fragment.encode()).hexdigest()})
    text += fragment + '\n'
(build / 'envelope_actual.inc').write_text(text, encoding='utf-8')

# This complete shared cancellation body is a dependency of the actual
# adapter receipt release method. PN ownership remains an excluded fixture
# collaborator, never an accepting replacement for receipt/protocol logic.
first, last = 'bool cancelPropagationDelivery(', 'bool commitPropagationDelivery('
assert contents[3].count(first) == 1, 'Ambiguous production receipt cancellation'
start = contents[3].index(first)
receipt_runtime = contents[3][start:contents[3].index(last, start)]
extracted.append({'source': names[3], 'first': first, 'last': last,
                  'sha256': hashlib.sha256(receipt_runtime.encode()).hexdigest()})
(build / 'receipt_runtime_actual.inc').write_text('namespace runtime\n{\n' + receipt_runtime + '\n}\n', encoding='utf-8')
ingestor_header_path = 'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/lxmf/lxmf_announce_ingestor.h'
ingestor_source_path = 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_announce_ingestor.cpp'
ingestor_header = (root / ingestor_header_path).read_text(encoding='utf-8')
ingestor_source = (root / ingestor_source_path).read_text(encoding='utf-8')
decl = 'namespace runtime {\n' + ingestor_header.split('using LocalDestinationResolver =', 1)[1].rsplit('} // namespace chat::lxmf::runtime', 1)[0]
decl = decl.replace('namespace runtime {\n', 'namespace runtime {\nusing LocalDestinationResolver =', 1) + '}\n'
impl = 'namespace runtime\n{' + ingestor_source.split('namespace chat::lxmf::runtime\n{', 1)[1]
(build / 'ingestor_decl.inc').write_text(decl, encoding='utf-8')
(build / 'ingestor_actual.inc').write_text(impl, encoding='utf-8')
names += [ingestor_header_path, ingestor_source_path]
voice_header_path = 'platform/esp/arduino_common/include/platform/esp/arduino_common/voice/vmp_pager_session.h'
voice_header = (root / voice_header_path).read_text(encoding='utf-8')
voice_constant = re.search(r'^inline constexpr uint32_t kLxmfAppDataPort = [^;]+;', voice_header, re.MULTILINE)
assert voice_constant is not None, 'Missing production VMP port constant'
voice_constant = voice_constant.group()
(build / 'vmp_port_actual.inc').write_text(voice_constant + '\n', encoding='utf-8')
extracted.append({'source': voice_header_path, 'first': 'inline constexpr uint32_t kLxmfAppDataPort =',
                  'last': '\n', 'sha256': hashlib.sha256(voice_constant.encode()).hexdigest()})
names += [voice_header_path]
names += ['modules/core_chat/src/infra/meshcore/crypto/ed25519/' + name for name in
          ('keypair.c', 'sign.c', 'verify.c', 'sha512.c', 'ge.c', 'fe.c', 'sc.c')]
names += ['modules/core_chat/src/infra/lxmf/lxmf_wire.cpp', 'modules/core_chat/src/infra/lxmf/lxmf_incoming_envelope.cpp',
          'modules/core_chat/src/infra/lxmf/lxmf_delivery_runtime.cpp', 'modules/core_chat/src/infra/lxmf/lxmf_delivery_view.cpp',
          'modules/core_chat/src/infra/lxmf/lxmf_payload_view.cpp', 'modules/core_chat/src/infra/reticulum/reticulum_wire.cpp',
          'modules/core_chat/src/infra/lxmf/lxmf_destination_registry.cpp', 'modules/core_chat/src/infra/lxmf/lxmf_path_manager.cpp',
          'modules/core_chat/src/infra/lxmf/lxmf_transport_runtime.cpp', 'modules/core_chat/src/infra/lxmf/lxmf_announce_projection.cpp',
          'modules/core_chat/src/infra/lxmf/lxmf_delivery_planner.cpp', 'modules/core_chat/src/infra/lxmf/lxmf_delivery_attempt_ledger.cpp',
          'modules/core_chat/src/infra/lxmf/lxmf_link_manager.cpp', 'modules/core_chat/src/infra/lxmf/lxmf_link_runtime.cpp',
          'modules/core_chat/src/infra/lxmf/lxmf_resource_runtime.cpp',
          'modules/core_chat/src/infra/mesh_peer_directory_core.cpp', 'modules/core_chat/src/infra/reticulum/announce_verifier.cpp',
          'modules/core_chat/src/infra/reticulum/path_request_wire.cpp',
          'modules/core_chat/src/infra/reticulum/link_handshake_wire.cpp',
          Path(__file__).relative_to(root).as_posix(), Path(__file__).with_name('envelope.cpp').relative_to(root).as_posix(),
          Path(__file__).with_name('CMakeLists.txt').relative_to(root).as_posix()]
names += [Path(__file__).with_name('reference_support.py').relative_to(root).as_posix()]
names += [Path(__file__).parent.parent.joinpath('requirements-reference.txt').relative_to(root).as_posix()]
names += [Path(__file__).parent.parent.joinpath(name).relative_to(root).as_posix() for name in
          ('reference_esp_envelope.py', 'reference_esp_author_recall.py', 'reference_esp_link_discovery.py',
           'reference_esp_strict_scalar.py')]
# Include repository headers reached transitively by the compiled source set.
# Unresolved system/platform-only includes are supplied by the host toolchain or
# excluded by the documented ESP environment ports, never replaced source text.
include_roots = [root / 'modules/core_chat/include', root / 'modules/core_sys/include',
                 root / 'platform/esp/arduino_common/include', root / 'platform/esp/common/include', build]
compiled = sorted({name for name in names if Path(name).suffix in ('.cpp', '.c') and
                   name not in (names[0], names[1], names[3], ingestor_source_path)})
pending = [root / name for name in compiled] + [build / name for name in
           ('envelope_actual.inc', 'receipt_runtime_actual.inc', 'ingestor_decl.inc', 'ingestor_actual.inc', 'vmp_port_actual.inc')]
seen = set()
while pending:
    path = pending.pop().resolve()
    if path in seen:
        continue
    seen.add(path)
    if not path.is_relative_to(build.resolve()):
        names.append(path.relative_to(root.resolve()).as_posix())
    for include in re.findall(r'^\s*#\s*include\s*[<"]([^">]+)[">]', path.read_text(encoding='utf-8'), re.MULTILINE):
        for directory in (path.parent, *include_roots):
            candidate = directory / include
            if candidate.is_file():
                pending.append(candidate)
                break
assert contents == [(root / name).read_text(encoding='utf-8') for name in names[:4]]
assert ingestor_header == (root / ingestor_header_path).read_text(encoding='utf-8')
assert ingestor_source == (root / ingestor_source_path).read_text(encoding='utf-8')
assert voice_header == (root / voice_header_path).read_text(encoding='utf-8')
source_hashes = {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in sorted(set(names))}
assert source_hashes == {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in source_hashes}
(build / 'source_dependencies.cmake').write_text('set(ESP_PEER_INPUTS\n' + ''.join(
    f'  "{(root / name).as_posix()}"\n' for name in source_hashes) + ')\n', encoding='utf-8')
(build / 'generation_manifest.json').write_text(json.dumps({
    'source_sha256': source_hashes,
    'compiled_sources': compiled,
    'extracted_fragments': extracted,
    'generated_files_sha256': {name: hashlib.sha256((build / name).read_bytes()).hexdigest() for name in
                               ('envelope_actual.inc', 'receipt_runtime_actual.inc', 'ingestor_decl.inc', 'ingestor_actual.inc', 'vmp_port_actual.inc')},
    'generated_sha256': hashlib.sha256(text.encode()).hexdigest(),
    'ingestor_decl_sha256': hashlib.sha256(decl.encode()).hexdigest(),
    'ingestor_actual_sha256': hashlib.sha256(impl.encode()).hexdigest(),
}, indent=2), encoding='utf-8')
