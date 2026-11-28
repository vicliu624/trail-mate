"""Compile unchanged B/F02 methods with explicit native environment ports.

The pre-existing fixture and generator are read-only inputs. This new scenario
does not overwrite their cache, executable or frozen acceptance records.
"""
from pathlib import Path
import hashlib
import json
import re
import subprocess
import sys

root, build = [Path(value).resolve() for value in sys.argv[1:3]]
peer_legacy = '--peer-legacy' in sys.argv[3:]
build.mkdir(parents=True, exist_ok=True)
base = root / 'tests/rns_lxmf_interop/esp_peer_interop'
subprocess.run([sys.executable, str(base / 'generate.py'), str(root), str(build)], check=True)
source_path = 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp'
header_path = 'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/lxmf/lxmf_adapter.h'
source = (root / source_path).read_text(encoding='utf-8')
header = (root / header_path).read_text(encoding='utf-8')
fragments = []
# Reuse only NVS/FreeRTOS/Arduino ports. The provider scenario's unrelated
# platform/ui ports must not shadow the real shared call-runtime headers.
port_root = root / 'tests/rns_lxmf_interop/esp_nvs_lxmf_tickets/ports'
port_inputs = [port_root / name for name in ('nvs.h', 'Arduino.h')]
port_inputs += sorted((port_root / 'freertos').glob('*.h'))
for port in port_inputs:
    copied = build / 'nvs_ports' / port.relative_to(port_root)
    copied.parent.mkdir(parents=True, exist_ok=True)
    copied.write_bytes(port.read_bytes())

def function(name, qualified=True):
    prefix = 'LxmfAdapter::' if qualified else ''
    pattern = r'^((?=\S)[^\n{};=]*\b' + re.escape(prefix + name) + r'\([^;{}]*?)\{'
    found = list(re.finditer(pattern, source, re.M))
    found = [match for match in found if not match.group(1).lstrip().startswith(('if ', 'if(', 'while ', 'return '))]
    assert len(found) == 1, (name, len(found))
    start, opening = found[0].start(), found[0].end() - 1
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    result = source[start:end] + '\n'
    fragments.append({'source': source_path, 'symbol': prefix + name, 'sha256': hashlib.sha256(result.encode()).hexdigest()})
    return result

symbols = ('~LxmfAdapter', 'retireNetworkPreparation', 'networkStampContextCurrent', 'refreshNetworkStampWork', 'cancelNetworkLinkPreparation', 'resetNetworkStampEgress',
           'prepareNetworkAnnounceStamp', 'pumpNetworkStampEgress', 'prepareNetworkLinkKeys',
           'queueNetworkLinkPayload', 'finishNetworkLinkPreparation', 'finishPreparedNetworkLink', 'pumpNetworkLinkPreparation',
           'startReticulumAudioCall', 'sendAnnounce', 'localDestinationHash', 'isLocalDestinationHash',
           'pathRequestDestinationHash', 'handlePathRequestPacket', 'closeLinkSession',
           'deliveryPostageTime', 'bindDeliveryTickets', 'reserveDeliveryPostage', 'queueDeliveryPostage',
           'matchesDeliveryPayload', 'matchesDeliveryUpload', 'deliveryPostageCurrent', 'deliveryPostageRetained',
           'resetDeliveryPostage', 'invalidateDeliveryTickets', 'pumpDeliveryPostage', 'dispatchPreparedDelivery',
           'observeVerifiedDeliveryTicket')
actual = ''.join(function(name) for name in symbols)
if not peer_legacy:
    actual += ''.join(function(name) for name in ('advertiseLinkResource', 'queueOutgoingResource'))
helpers = ''.join(function(name, False) for name in (
    'appendMsgpackByte', 'appendMsgpackBytes', 'appendMsgpackArrayHeader', 'appendMsgpackMapHeader',
    'appendMsgpackBool', 'appendMsgpackUint', 'appendMsgpackBin', 'packPropagationAnnounceAppData',
    'destinationHashForServiceAspect', 'callDestinationHashForIdentity', 'isLoRaInterfaceId'))
if not peer_legacy:
    helpers += function('resourceHashmapSegmentCapacity', False)
    for name in ('kResourceWindowSize', 'kResourceMapHashLen'):
        constant = re.search(r'^constexpr [^;\n]+\b' + name + r' = [^;]+;', source, re.M)
        assert constant, name
        helpers = constant.group() + '\n' + helpers
(build / 'network_egress_actual.inc').write_text(actual, encoding='utf-8')
(build / 'network_egress_helpers.inc').write_text(helpers, encoding='utf-8')
def lifecycle_function(path, symbol):
    content = (root / path).read_text(encoding='utf-8')
    matches = list(re.finditer(r'^((?=\S)[^\n{};=]*\b' + re.escape(symbol) + r'\([^;{}]*?)\{', content, re.M))
    assert len(matches) == 1, symbol
    start, cursor = matches[0].start(), matches[0].end()
    depth = 1
    while depth:
        depth += (content[cursor] == '{') - (content[cursor] == '}')
        cursor += 1
    body = content[start:cursor] + '\n'
    fragments.append({'source': path, 'symbol': symbol, 'sha256': hashlib.sha256(body.encode()).hexdigest()})
    return body

router_path = 'platform/esp/arduino_common/src/chat/infra/mesh_adapter_router.cpp'
reticulum_path = 'platform/esp/arduino_common/src/chat/infra/reticulum/reticulum_adapter.cpp'
context_path = 'platform/esp/arduino_common/src/app_context.cpp'
lifecycle = 'namespace chat\n{\n' + ''.join(lifecycle_function(router_path, 'MeshAdapterRouter::' + name) for name in (
    'retireReticulumPreparation', 'discardInactiveReticulumForReplacement', 'reuseActiveReticulum')) + '}\n'
lifecycle += 'namespace chat::reticulum\n{\n' + lifecycle_function(reticulum_path, 'ReticulumAdapter::retireNetworkPreparation') + '}\n'
lifecycle += 'namespace app\n{\n' + lifecycle_function(context_path, 'AppContext::switchMeshProtocol') + '}\n'
(build / 'lifecycle_actual.inc').write_text(lifecycle, encoding='utf-8')

peer_source = (base / 'envelope.cpp').read_text(encoding='utf-8')
text = peer_source
text = text[:text.index('int esp_envelope_review_main()')]
text = '#include "chat/infra/reticulum/network_stamp_link_wire.h"\n#include "chat/infra/lxmf/lxmf_path_response_budget.h"\n#include "platform/ui/reticulum_announce_clock.h"\n#include "platform/ui/reticulum_call_runtime.h"\n#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_call_profile.h"\n#include "platform/esp/arduino_common/chat/infra/lxmf/lxmf_runtime_budget.h"\n#include <openssl/rand.h>\n' + text
text = '#include "chat/infra/lxmf/lxmf_announce_readiness.h"\n' + text
text = 'namespace platform::ui::screen { void disable_sleep(); void enable_sleep(); }\n#include "platform/ui/reticulum_network_work.h"\n' + text
text = '''#include "chat/time_utils.h"
#include "chat/infra/lxmf/lxmf_resource_wire.h"
#include "chat/infra/lxmf/lxmf_delivery_postage_owner.h"
#include "chat/infra/lxmf/lxmf_ticket_coordinator.h"
#include "chat/infra/lxmf/lxmf_delivery_ticket_fields.h"
#include "platform/esp/arduino_common/chat/infra/store/esp_nvs_lxmf_tickets.h"
namespace platform::esp::arduino_common::storage {
chat::infra::EspNvsLxmfTickets& lxmf_ticket_provider();
}
''' + text
telephony_path = 'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/lxmf/lxmf_lxst_telephony_client.h'
telephony_header = (root / telephony_path).read_text(encoding='utf-8')
telephony_decl = 'namespace runtime\n{' + telephony_header.split('namespace chat::lxmf::runtime\n{', 1)[1]
(build / 'telephony_decl.inc').write_text(telephony_decl, encoding='utf-8')
text = text.replace('#include "ingestor_decl.inc"', '#include "ingestor_decl.inc"\n#include "telephony_decl.inc"')
text = text.replace('namespace sys\n{', 'namespace sys\n{\nbool has_fresh_epoch_observation(uint32_t) { return false; }', 1)
text = text.replace('namespace rtnet =', 'constexpr uint32_t kPropagationTransferLimitKb = 64, kPropagationSyncLimitKb = 64;\nconstexpr uint8_t kPropagationMetaName = 1;\nnamespace rtnet =', 1)
text = re.sub(r'namespace platform::ui::reticulum_call\s*\{.*?\} // namespace platform::ui::reticulum_call', '', text, count=1, flags=re.S)
text = text.replace('static const chat::reticulum::ReticulumNetworkConfig config{};', 'static chat::reticulum::ReticulumNetworkConfig config{};')
text = text.replace('} // namespace platform::ui::reticulum_network_config', 'Status fixture_status = [] { Status value; value.valid = true; value.generation = 1; return value; }();\nStatus status() { return fixture_status; }\n} // namespace platform::ui::reticulum_network_config')
text = text.replace('constexpr InterfaceId kInvalidInterfaceId = 0;', 'constexpr InterfaceId kInvalidInterfaceId = 0, kLoRaInterfaceId = 1;')
text = text.replace('namespace rtnet =', 'constexpr size_t kMaxPendingPropagationUploads = 4;\nconstexpr uint32_t kPropagationUploadTtlMs = 600000;\nnamespace rtnet =', 1)
if not peer_legacy:
    text = text.replace('void fillRandomBytes(uint8_t* data, size_t size) { std::memset(data, 0x44, size); }',
                        'void fillRandomBytes(uint8_t* data, size_t size) { if (!data || RAND_bytes(data, static_cast<int>(size)) != 1) throw std::runtime_error("host RNG"); }')
    text = text.replace('for (size_t i = 0; i < 32; ++i) private_key[i] = static_cast<uint8_t>(0x40 + i);',
                        'if (RAND_bytes(private_key, 32) != 1) throw std::runtime_error("host curve RNG");')
text = text.replace('bool isReady() const { return true; }', 'bool isReady() const { return ready_; }', 1)
text = text.replace('std::array<uint8_t, 16> destination{};', '''std::array<uint8_t, 16> destination{}, identifier{};
    const uint8_t* identityHash() const { return identifier.data(); }
    bool fresh[3]{true, true, true};
    bool hasFreshAnnouncePermit(uint8_t purpose) const { return purpose < 3 && fresh[purpose]; }
    void consumeFreshAnnouncePermit(uint8_t purpose) { if (purpose < 3) fresh[purpose] = false; }
    void noteAnnounceState(uint8_t, ReticulumAnnounceState) {}''')
if 'const uint8_t* identityHash() const { return identity_hash.data(); }' in text:
    text = text.replace('    const uint8_t* identityHash() const { return identifier.data(); }\n', '')
text = text.replace('reticulum::fullHash(combined, sizeof(combined), hash);',
                    'reticulum::fullHash(combined, sizeof(combined), hash); std::memcpy(identifier.data(), hash, 16);')
first = header.index('    reticulum::NetworkStampEgress network_stamp_egress_;')
fields = header[first:header.index('    runtime::DeferredDiscoveryQueue deferred_discovery_;', first)]
delivery_first = header.index('    using DeliveryOwner = postage::DeliveryPostageOwner;')
delivery_fields = header[delivery_first:first]
delivery_decl_first = header.index('    bool bindDeliveryTickets();')
delivery_declarations = header[delivery_decl_first:header.index('    bool queuePropagationUpload(', delivery_decl_first)]
# Both accounting tokens must precede every dynamic carrier in this fixture,
# matching the production reverse-destruction contract.
text = text.replace('    LxmfIdentity identity_;', delivery_fields + delivery_declarations + '\n    using PendingPropagationUpload = runtime::PendingPropagationUpload;\n    LxmfIdentity identity_;', 1)
# Move the alias before the extracted declaration that consumes it.
text = text.replace(delivery_fields, '    using PendingPropagationUpload = runtime::PendingPropagationUpload;\n' + delivery_fields, 1)
text = text.replace('    using PendingPropagationUpload = runtime::PendingPropagationUpload;\n    LxmfIdentity identity_;', '    LxmfIdentity identity_;', 1)
text = text.replace('    LxmfAdapter()\n    {', '    LxmfAdapter() : delivery_tickets_(::platform::esp::arduino_common::storage::lxmf_ticket_provider())\n    {', 1)
text = text.replace('        runtime::PropagationRuntime& state() { throw std::runtime_error("unexpected propagation receipt state"); }', '''        runtime::PropagationRuntime fixture_state;
        runtime::PropagationRuntime& state() { return fixture_state; }
        bool canQueueUpload(size_t maximum) const { return fixture_state.pending_uploads.size() < maximum; }
        struct ExcludedStamp { void reset() { throw std::runtime_error("excluded PN stamping"); } } excluded_stamp;
        ExcludedStamp& stamp() { return excluded_stamp; }''', 1)
decl_first = header.index('    bool networkStampContextCurrent() const;')
declarations = header[decl_first:header.index('    void maintainGatewayDiscovery();', decl_first)]
text = text.replace('    runtime::AnnounceIngestor announce_ingestor_;', '    runtime::AnnounceIngestor announce_ingestor_;\n' + fields + declarations + '''
    using RuntimeBudget = runtime::RuntimeBudget;
    uint32_t network_config_generation_ = 1;
    runtime::PathResponseBudget path_response_budget_;
    reticulum::interfaces::InterfaceId active_ingress_interface_id_ = 1;
    RuntimeBudget fixture_budget{4, 1, true, true, true, true, false, false, "fixture"};
    RuntimeBudget makeRuntimeBudget() const { return fixture_budget; }
    bool sendAnnounce(LocalDestinationKind, reticulum::PacketContext, uint8_t = 0, ::platform::ui::reticulum_announce_clock::NextStatus* = nullptr);
    void localDestinationHash(LocalDestinationKind, uint8_t*) const;
    bool isLocalDestinationHash(const uint8_t*, LocalDestinationKind*) const;
    void pathRequestDestinationHash(uint8_t*);
    bool handlePathRequestPacket(const reticulum::ParsedPacket&);
    void closeLinkSession(LinkSession&, runtime::LinkCloseReason);
    MeshActionResult startReticulumAudioCall(const ReticulumPeerIdentity&);
    ~LxmfAdapter();
    void retireNetworkPreparation();
    const char* effectiveDisplayName() const { return "B actual emitter"; }
    struct { uint64_t pending_generation = 0; std::array<uint8_t, 16> destination{}; } local_propagation_;
''')
if 'runtime::PropagationServerLocalDrain local_propagation_;' in text:
    text = text.replace('    struct { uint64_t pending_generation = 0; std::array<uint8_t, 16> destination{}; } local_propagation_;\n', '')
# The aliases precede actual extracted declarations that use them.
text = text.replace('    using PeerInfo = runtime::PeerInfo;', '    using RuntimeBudget = runtime::RuntimeBudget;\n    using PeerInfo = runtime::PeerInfo;')
text = text.replace('    using LinkState = runtime::LinkState;', '    using LinkState = runtime::LinkState;\n    using LinkCloseReason = runtime::LinkCloseReason;')
text = text.replace('    using RuntimeBudget = runtime::RuntimeBudget;\n    uint32_t network_config_generation_', '    uint32_t network_config_generation_')
text = text.replace('        bool runtimeStarted(const LinkSession&) { return false; }', '''
        bool runtimeStarted(const LinkSession&) { return false; }
        void beginCallerSession(LinkSession& session, ReticulumCallWireProfile profile, uint16_t, uint32_t) { session.call_wire_profile = profile; }
        uint16_t profile(const LinkSession&) { return call_profile::kEmbeddedLxstProfile; }
        void markRuntimeStarted(LinkSession&, bool) {}
        reticulum::lxst::call::Transition dispatch(LinkSession&, const reticulum::lxst::call::Event&, uint32_t, reticulum::lxst::call::Phase*) { return {}; }''')
text, count = re.subn(r'    struct\s*\{\s*bool runtimeStarted\(.*?\} lxst_telephony_client_;',
                      '    runtime::LxstTelephonyClient lxst_telephony_client_;', text, count=1, flags=re.S)
assert count == 1, 'missing fixture telephony collaborator boundary'
text = text.replace('        void sent(MessageId) { ++sent_count; }', '        unsigned failed_count = 0;\n        void failed(MessageId) { ++failed_count; }\n        void sent(MessageId) { ++sent_count; }')
text = text.replace('        unsigned failed_count = 0;', '        unsigned queued_count = 0;\n        void queued(MessageId) { ++queued_count; }\n        unsigned failed_count = 0;', 1)
text = text.replace('        uint8_t path_request_packet[500]', '        uint8_t announce_tx_signed[500]{}, announce_tx_payload[500]{}, announce_tx_packet[500]{};\n        uint8_t path_request_packet[500]')
text = text.replace('            if (id != 1) return false;', '            if (id != 1 && id != 32) return false;')
text = text.replace('        bool isInterfaceSelected(uint8_t id) const { return id == 1; }', '''
        bool isInterfaceSelected(uint8_t id) const { return id == 1 || id == 32; }
        bool wifiGatewayConfigured() const { return true; }
        bool hasReadyWifiGateway() const { return true; }
        void maintain() {}
''')
text = text.replace('            bool reachedRequiredInterfaces() const { return true; }',
                    '            bool lora_ok = true, lora_required = false, wifi_ok = true, wifi_required = false;\n            bool reachedRequiredInterfaces() const { return true; }')
text = text.replace('        bool sendPacketWifiOnly(const uint8_t*, size_t, Args...) { return false; }',
                    '        bool sendPacketWifiOnly(const uint8_t* data, size_t size, Args...) { return sendPacketOn(32, data, size); }')
text = text.replace('    struct PropagationPeerState\n    {\n    };', '    struct PropagationPeerState { uint8_t propagation_hash[16]{}; };\n    bool preparePropagationPeer(const PropagationPeerState&, PeerInfo*) { throw std::runtime_error("excluded PN peer"); }')
if not peer_legacy:
    excluded_resource = '''    template <typename... Args>
    bool queueOutgoingResource(Args...) { throw std::runtime_error("unexpected large message"); }'''
    assert text.count(excluded_resource) == 1
    text = text.replace(excluded_resource, '''    using LinkResourceTransfer = runtime::LinkResourceTransfer;
    bool queueOutgoingResource(LinkSession&, const uint8_t*, size_t, uint8_t, const uint8_t*, size_t, uint32_t);
    bool advertiseLinkResource(LinkSession&, LinkResourceTransfer&, uint32_t);''')
    text = text.replace('        uint8_t path_request_packet[500]',
                        '        uint8_t resource_advertisement[500]{};\n        uint8_t path_request_packet[500]', 1)
text = text.replace('        void markSyncFailed() {', '        PeerInfo scratch; PeerInfo& peerScratch() { return scratch; }\n        void markSyncFailed() {')
text = text.replace('#include "envelope_actual.inc"', '#include "network_egress_helpers.inc"\n#include "envelope_actual.inc"\n#include "network_egress_actual.inc"')
if peer_legacy:
    # Preserve the old peer scenarios and oracle. Only their environment now
    # supplies current concrete owners and the explicit worker scheduling step.
    text = ('namespace chat::lxmf { class LxmfAdapter; }\n'
            'namespace legacy_peer { void initialize(chat::lxmf::LxmfAdapter&); '
            'void drive(chat::lxmf::LxmfAdapter&); }\n') + text
    constructor_end = 'if (!announce_ingestor_.networkStampIngress().configure(stamp_options)) throw std::runtime_error("stamp ingress init");'
    assert text.count(constructor_end) == 1
    text = text.replace(constructor_end, constructor_end + '\n        ::legacy_peer::initialize(*this);', 1)
    text, public_calls = re.subn(r'(const auto (?:attempt|retry|initial|queued) = adapter\.sendTextToReticulumDestination\([^;]+;)',
                                r'\1\n            ::legacy_peer::drive(adapter);', text)
    assert public_calls == 4
    assert text.count('    MeshIncomingText first;') == 1
    text = text.replace('    MeshIncomingText first;', '    ::legacy_peer::drive(adapter);\n    MeshIncomingText first;', 1)
(build / 'esp_fixture.cpp').write_text(text, encoding='utf-8')
with (build / 'esp_fixture.cpp').open('a', encoding='utf-8') as output:
    if peer_legacy:
        output.write('\n#define main unused_actual_b_entry\n#include "esp_cases.inc"\n#undef main\n')
        output.write(r'''
namespace legacy_peer {
void initialize(chat::lxmf::LxmfAdapter& adapter)
{
    f02::resetStore();
    f02::setup(adapter);
    auto& policy = configuration().stamps;
    policy.stamp_destinations = policy.stamp_path_requests = policy.stamp_link_requests = false;
    policy.enforce_announces = policy.enforce_path_requests = policy.enforce_link_requests = false;
}
void drive(chat::lxmf::LxmfAdapter& adapter)
{
    const auto& policy = configuration().stamps;
    if (policy.stamp_destinations || policy.stamp_path_requests || policy.stamp_link_requests ||
        policy.enforce_announces || policy.enforce_path_requests || policy.enforce_link_requests)
        throw std::runtime_error("legacy peer fixture entered an enabled-stamp profile");
    for (unsigned turn = 0; turn < 2000; ++turn)
    {
        f02::service();
        adapter.pumpDeliveryPostage();
        adapter.pumpNetworkStampEgress(adapter.fixture_budget);
        if (!adapter.network_link_.live && (adapter.delivery_.phase == Adapter::DeliveryContinuation::Phase::Idle ||
                                            adapter.delivery_.phase == Adapter::DeliveryContinuation::Phase::Transferred)) return;
    }
    throw std::runtime_error("legacy peer worker scheduling did not reach its original wire boundary");
}
}
''')
        tail = peer_source[peer_source.index('int esp_envelope_review_main()'):]
        assert tail.count('        chat::MeshIncomingText incoming;') == 1
        tail = tail.replace('        chat::MeshIncomingText incoming;',
                            '        ::legacy_peer::drive(adapter);\n        chat::MeshIncomingText incoming;')
        output.write(tail)
    else:
        output.write('\n#include "esp_cases.inc"\n')
manifest = json.loads((build / 'generation_manifest.json').read_text())
manifest['B_actual_methods'] = fragments
manifest['B_actual_fields_sha256'] = hashlib.sha256(fields.encode()).hexdigest()
manifest['F02_actual_fields_sha256'] = hashlib.sha256(delivery_fields.encode()).hexdigest()
manifest['F02_actual_declarations_sha256'] = hashlib.sha256(delivery_declarations.encode()).hexdigest()
manifest['B_actual_declarations_sha256'] = hashlib.sha256(declarations.encode()).hexdigest()
for path in (Path(__file__), root / header_path, root / router_path, root / reticulum_path, root / context_path):
    manifest['source_sha256'][path.relative_to(root).as_posix()] = hashlib.sha256(path.read_bytes()).hexdigest()
for port in port_inputs:
    manifest['source_sha256'][port.relative_to(root).as_posix()] = hashlib.sha256(port.read_bytes()).hexdigest()
    manifest['generated_files_sha256']['nvs_ports/' + port.relative_to(port_root).as_posix()] = hashlib.sha256(port.read_bytes()).hexdigest()
manifest['source_sha256'][telephony_path] = hashlib.sha256((root / telephony_path).read_bytes()).hexdigest()
for name in ('network_egress_actual.inc', 'network_egress_helpers.inc', 'esp_fixture.cpp', 'telephony_decl.inc', 'lifecycle_actual.inc'):
    manifest['generated_files_sha256'][name] = hashlib.sha256((build / name).read_bytes()).hexdigest()
pending = [build / 'esp_fixture.cpp',
           root / 'modules/core_sys/src/platform/ui/reticulum_call_runtime.cpp',
           root / 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_lxst_telephony_client.cpp',
           root / 'modules/core_chat/src/infra/mesh_adapter_router_core.cpp',
           root / 'modules/core_chat/src/infra/mesh_protocol_utils.cpp']
include_roots = [build, Path(__file__).parent, Path(__file__).parent / 'fakes',
                 build / 'nvs_ports',
                 root / 'third_party/rweather_crypto',
                 *list((root / 'modules').glob('*/include')), root / 'platform/esp/arduino_common/include',
                 root / 'platform/esp/common/include']
seen = set()
while pending:
    path = pending.pop().resolve()
    if path in seen: continue
    seen.add(path)
    if not path.is_relative_to(build):
        manifest['source_sha256'][path.relative_to(root).as_posix()] = hashlib.sha256(path.read_bytes()).hexdigest()
    for included in re.findall(r'^\s*#\s*include\s*[<"]([^">]+)[">]', path.read_text(encoding='utf-8'), re.M):
        for directory in (path.parent, *include_roots):
            candidate = directory / included
            if candidate.is_file(): pending.append(candidate); break
for path in Path(__file__).parent.iterdir():
    if path.is_file(): manifest['source_sha256'][path.relative_to(root).as_posix()] = hashlib.sha256(path.read_bytes()).hexdigest()
manifest['scope'] = 'ESP B/F02 native production-body/source closure, concrete ticket provider, and explicit peer/NVS ports; final compiler dependency/object audit is separate. No Linux Worker or firmware execution claim.'
if peer_legacy:
    manifest['scope'] = 'Existing peer scenarios over the current actual B/F02 declarations, methods and provider; explicit disabled-stamp policy and worker scheduling ports. Original peer assertions/oracles are retained; this entry does not run the B/F02 acceptance matrices.'
(build / 'source_dependencies.cmake').write_text('set(ESP_PEER_INPUTS\n' + ''.join(
    f'  "{(root / name).as_posix()}"\n' for name in sorted(manifest['source_sha256'])) + ')\n', encoding='utf-8')
(build / 'generation_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
