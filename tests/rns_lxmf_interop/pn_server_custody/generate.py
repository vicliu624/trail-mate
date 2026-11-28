"""Extract released production PN methods intact over explicit host environment ports."""
from pathlib import Path
import hashlib, json, re, sys
root, build, parent = (Path(value).resolve() for value in sys.argv[1:])
text = (parent / 'incoming_fixture.inc').read_text(encoding='utf-8')
# Newer peer fixtures already expose the same deterministic identity hash.
# Keep their accessor when the older incoming fixture injects a duplicate.
legacy_identity_accessor = '    const uint8_t* identityHash() const { return identity_hash_.data(); }'
peer_identity_accessor = '    const uint8_t* identityHash() const { return identity_hash.data(); }'
if peer_identity_accessor in text:
    assert text.count(peer_identity_accessor) == 1
    assert text.count(legacy_identity_accessor) == 1
    text = text.replace(legacy_identity_accessor, '', 1)
# The peer fixture gained the earlier G03 receipt seam after this parent
# fixture was frozen. Deduplicate declarations only; production bodies below
# remain byte-for-byte current source extracts.
stub_start = text.index('    struct\n    {\n        runtime::PropagationRuntime& state()')
stub_end = text.index('    } propagation_client_;', stub_start) + len('    } propagation_client_;')
text = text[:stub_start] + text[stub_end:]
for declaration in (
 '    runtime::IncomingReceiptLedger<24> incoming_receipts_;',
 '    const runtime::IncomingReceiptTransport* active_incoming_receipt_ = nullptr;',
 '    bool* active_incoming_receipt_failed_ = nullptr;',
 '    void releaseIncomingReceipt(const runtime::IncomingReceipt&);'):
    assert text.count(declaration) == 2, declaration
    text = text.replace(declaration, '', 1)
pattern = r'    runtime::IncomingReceiptLedger<24>::Reservation reserveIncomingReceipt\(\s*const MeshIncomingText&, const uint8_t\*, const uint8_t\*, LinkSession\*\);'
text, removed = re.subn(pattern, '', text, count=1)
assert removed == 1
envelope = (parent/'envelope_actual.inc').read_text(encoding='utf-8')
incoming = (parent/'incoming_actual.inc').read_text(encoding='utf-8')
for name in ('releaseIncomingReceipt','reserveIncomingReceipt'):
    pattern = re.compile(r'^.*LxmfAdapter::'+name+r'\(',re.M)
    match = pattern.search(envelope)
    assert match
    begin = match.start()
    end = envelope.index('\n}', match.end()) + 2
    body = envelope[begin:end]
    assert body in incoming, 'Duplicated receipt body must be exactly the same production source'
    envelope = envelope[:begin] + envelope[end:]
# G01 B is independently owned and is not part of this receive target. Its
# methods were included incidentally by the older peer fixture. Fail loudly
# if this target reaches any outgoing preparation/path/message operation.
unused_egress_ports = ('sendPathRequest', 'sendPathRequestForDestination',
    'ensureOutboundLinkSession', 'prepareLinkRequest', 'sendLinkRequest', 'dispatchLxmfPayload',
    'flushDeferredLinkPayloads', 'sendTextDetailed', 'sendTextToResolvedPeer', 'sendTextToReticulumDestination')
for name in unused_egress_ports:
    match = re.search(r'^.*LxmfAdapter::'+name+r'\(', envelope, re.M)
    assert match, name
    begin = match.start()
    brace = envelope.index('\n{', match.end())
    end = envelope.index('\n}', brace + 2) + 2
    envelope = envelope[:brace] + '\n{ throw std::runtime_error("unused G01 egress host port: '+name+'"); }' + envelope[end:]
(build/'envelope_actual.inc').write_text(envelope, newline='\n')
text = '#include "chat/infra/lxmf/lxmf_delivery_ticket_fields.h"\n' + text
outgoing_declaration = '    MeshSendResult sendTextDetailed('
assert text.count(outgoing_declaration) == 1
text = text.replace(outgoing_declaration,
    '    MeshSendResult sendTextToResolvedPeer(ChannelId, const std::string&, PeerInfo&);\n' + outgoing_declaration, 1)
class_end = text.rfind('\n};', 0, text.index('#include "envelope_actual.inc"'))
assert class_end >= 0
text = text[:class_end] + '''
    void observeVerifiedDeliveryTicket(const PeerInfo&, const EnvelopeView& envelope)
    {
        // This PN/inbox scenario has no F02 ticket-admission owner. Preserve
        // normal absent/invalid optional fields, and reject scope expansion.
        LxmfTicketKey key;
        std::copy_n(envelope.destination_hash, 16, key.local_source.begin());
        std::copy_n(envelope.source_hash, 16, key.remote_destination.begin());
        LxmfDeliveryTicket ticket;
        if (extractDeliveryTicketField(envelope.packed_payload, key, ticket) == DeliveryTicketFieldStatus::Present)
            throw std::runtime_error("unexpected F02 ticket observation in PN custody fixture");
    }
''' + text[class_end:]
def replace(old, new):
    global text
    assert text.count(old) == 1, old
    text = text.replace(old, new, 1)
replace('struct QuietSerial\n{', 'inline bool resource_diagnostics = false;\nstruct QuietSerial\n{')
replace('void printf(const char*, Args...) {}',
        'void printf(const char* format, Args... args) { if (resource_diagnostics) std::fprintf(stderr, format, args...); }')
replace('bool handlePropagationBatch(LinkSession&, const uint8_t*, size_t)\n    {\n        throw std::runtime_error("unexpected propagation receive");\n    }',
'''runtime::PropagationServerPending pending_propagation_;
    uint64_t network_config_generation_ = 0;
    static constexpr size_t kMaxPropagationEntries = 16, kMaxPropagationPeers = 16;
    bool handlePropagationBatch(LinkSession&, const uint8_t*, size_t,
        const runtime::IncomingReceiptTransport* = nullptr, bool* = nullptr,
        runtime::ResourceStorage<uint8_t>* = nullptr, runtime::LinkResourceTransfer* = nullptr);
    void pumpPropagationCustody();''')
local_drain = 'runtime::PropagationServerLocalDrain local_propagation_;'
if local_drain not in text:
    replace('void pumpPropagationCustody();', local_drain + '\n    void pumpPropagationCustody();')
assert text.count(local_drain) == 1
if 'void pumpPropagationLocalDelivery();' not in text:
    replace('void pumpPropagationCustody();', 'void pumpPropagationCustody();\n    void pumpPropagationLocalDelivery();')
assert text.count('void pumpPropagationLocalDelivery();') == 1
replace('''if (kind != LocalDestinationKind::Delivery)
            throw std::runtime_error("unexpected non-delivery destination resolution");
        std::memcpy(output, identity_.destinationHash(), 16);''', '''if (kind == LocalDestinationKind::Delivery)
            std::memcpy(output, identity_.destinationHash(), 16);
        else std::memset(output, 0x60 + static_cast<unsigned>(kind), 16);''')
replace('template <typename... Args>\n    bool handlePropagationRequest(Args&&...)\n    {\n        throw std::runtime_error("unexpected propagation request");\n    }',
'''bool handlePropagationRequest(LinkSession&, const DecodedLinkRequest&, const uint8_t*, size_t);''')
replace('template <typename... Args>\n    bool sendLinkResponse(Args&&...)\n    {\n        throw std::runtime_error("unexpected Link request");\n    }',
'''runtime::ResourcePayloadBuffer last_response;
    bool sendLinkResponse(LinkSession&, const uint8_t*, size_t, const uint8_t* data, size_t size, bool)
    { last_response.assign(data, data + size); return true; }''')
replace('static const chat::reticulum::ReticulumNetworkConfig config{};',
'''static const chat::reticulum::ReticulumNetworkConfig config = [] {
        chat::reticulum::ReticulumNetworkConfig value{};
        value.propagation.service_enabled = true;
        return value;
    }();''')
egress_include = ('#include "chat/infra/reticulum/network_stamp_link_wire.h"\n'
    if re.search(r'\breticulum::wipeNetworkPrivateBytes\s*\(', incoming) else '')
text = '#include "resource_environment.h"\n#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_propagation_server.h"\n' + egress_include + text
source_name = 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp'
source = (root / source_name).read_text(encoding='utf-8')
a = source.index('bool LxmfAdapter::handlePropagationBatch(')
b = source.index('bool LxmfAdapter::acceptPropagatedDelivery(', a)
actual = source[a:b]
client_source=(root/'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_propagation_client.cpp').read_text(encoding='utf-8')
client_first=client_source.index('bool PropagationClient::planBatchAcceptance(')
client_last=client_source.index('#if !defined(TRAIL_MATE_RETICULUM_PARSE_ONLY)',client_first)
client_forward=client_source[client_first:client_last]
actual += '\nnamespace runtime {\n'+client_forward+'\n}\n'
first = source.index('void destinationHashForServiceAspect(')
last = source.index('\n}', source.index('void destinationHashForAspect(', first)) + 2
actual = source[first:last] + '\n' + actual
text += '\nnamespace chat::lxmf {\n' + actual + '\n}\n'
(build / 'server_fixture.inc').write_text(text, newline='\n')
manifest = json.loads((parent / 'generation_manifest.json').read_text(encoding='utf-8'))
manifest['unused_egress_host_ports'] = list(unused_egress_ports)
manifest['server_extracted_sha256'] = hashlib.sha256(actual.encode()).hexdigest()
manifest['server_forward_sha256'] = hashlib.sha256(client_forward.encode()).hexdigest()
names = [source_name,
 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_propagation_client.cpp',
 'third_party/rweather_crypto/SHA256.cpp',
 'third_party/rweather_crypto/Hash.cpp',
 'third_party/rweather_crypto/Crypto.cpp',
 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_propagation_server.cpp',
 'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/lxmf/lxmf_propagation_server.h',
 'platform/esp/arduino_common/src/storage/sd_record_file_io.cpp',
 'platform/esp/common/src/storage/propagation_custody_file_store.cpp']
names += [p.relative_to(root).as_posix() for p in Path(__file__).parent.rglob('*') if p.is_file()]
pending = [root / name for name in names]
seen = set()
includes = [root / p for p in ('modules/core_chat/include','modules/core_sys/include',
 'modules/core_hostlink/include','modules/core_geocaching/include','third_party/rweather_crypto',
 'platform/linux/common/include','platform/esp/common/include','platform/esp/arduino_common/include')]
includes.insert(0, Path(__file__).parent / 'ports')
while pending:
    p = pending.pop().resolve()
    if p in seen: continue
    seen.add(p)
    manifest['source_sha256'][p.relative_to(root.resolve()).as_posix()] = hashlib.sha256(p.read_bytes()).hexdigest()
    for inc in re.findall(r'^\s*#\s*include\s*[<"]([^">]+)[">]',p.read_text(encoding='utf-8'),re.M):
        if '/' not in inc and not inc.endswith(('.h','.hpp')):
            continue # Standard C++ headers have no repository file candidate.
        for directory in (p.parent,*includes):
            f = directory / inc
            if f.is_file():
                pending.append(f)
                break
manifest['generated_files_sha256']['server_fixture.inc'] = hashlib.sha256(text.encode()).hexdigest()
manifest['generated_files_sha256']['envelope_actual.inc'] = hashlib.sha256(envelope.encode()).hexdigest()
manifest['environment_ports'] += [
 'POSIX FILE/fsync SD port with explicit media-session and I/O-failure controls',
 'shared software SHA256 behind the mbedtls storage-hash host API',
 'server response capture after actual authenticated request planner',
 'bounded pump invocation; processRuntime scheduling source reviewed']
(build / 'server_manifest.json').write_text(json.dumps(manifest,indent=2))
