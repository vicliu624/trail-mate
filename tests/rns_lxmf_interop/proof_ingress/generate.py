"""Compose existing socket collaborators with actual production TCP queue and proof code."""
from pathlib import Path
import hashlib
import json
import sys
import re

root, output = map(Path, sys.argv[1:])
output.mkdir(parents=True, exist_ok=True)

def read(name):
    return (root / name).read_text(encoding='utf-8').replace('\r\n', '\n')

def between(text, first, last):
    start = text.index(first)
    end = text.index(last, start + len(first))
    return text[start:end]

def replace_once(text, old, new):
    assert text.count(old) == 1, old
    return text.replace(old, new, 1)

gateway_cmake = read('tests/reticulum_gateway/CMakeLists.txt')
gateway_names = ('STOP', 'ONLINE', 'CONNECT', 'MAINTAIN', 'SELECT', 'RECEIVE', 'CONFIGURE', 'DISCOVERED', 'SEND', 'FRAME')
gateway_boundaries = re.findall(r'extract_between\("([^"]+)" "([^"]+)" ([A-Z]+)\)', gateway_cmake)
gateway_boundaries = [entry for entry in gateway_boundaries if entry[2] in gateway_names]
assert tuple(entry[2] for entry in gateway_boundaries) == gateway_names
gateway_source = read('platform/esp/arduino_common/src/chat/infra/reticulum/reticulum_interfaces.cpp')
(output / 'gateway_actual.inc').write_text('\n'.join(between(gateway_source, first, last) for first, last, _ in gateway_boundaries), encoding='utf-8')

interfaces = read('platform/esp/arduino_common/src/chat/infra/reticulum/reticulum_interfaces.cpp')
header = read('platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/reticulum/reticulum_interfaces.h')
adapter = read('platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp')
identity = read('platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_identity.cpp')
types = between(header, 'enum class InterfaceKind', 'struct TxResult')
(output / 'carrier_types.inc').write_text('namespace chat::reticulum::interfaces {\n' + types + '\n}\n', encoding='utf-8')
queued = between(header, '    struct QueuedPacket', '    static constexpr size_t kRxQueueDepth')
fixture = read('tests/reticulum_gateway/test_gateway.cpp').split('int main()')[0]
fixture = replace_once(fixture, '    bool transport_enabled_ = true;', queued + '''
    QueuedPacket poll_scratch_{}, enqueue_scratch_{};
    uint32_t rx_stats_last_log_ms_ = 0, rx_stats_frames_ = 0, rx_stats_priority_frames_ = 0, rx_stats_drops_ = 0;
    bool transport_enabled_ = true;''')
fixture = replace_once(fixture, 'sys::RingBuffer<unsigned, 8>', 'sys::RingBuffer<QueuedPacket, 8>')
fixture = replace_once(fixture, 'sys::RingBuffer<unsigned, 4>', 'sys::RingBuffer<QueuedPacket, 4>')
enqueue_stub = between(fixture, '    void enqueueFrame(', '    uint32_t rx_stats_read_skips_')
fixture = replace_once(fixture, enqueue_stub, '''    void enqueueFrame(const uint8_t*, size_t);
    bool pollPacket(RxPacket*);
    void fillRxMeta(RxMeta*) const;
''')
fixture = replace_once(fixture, '    int available() const { return 0; }\n    int read() { return -1; }', '''    std::vector<uint8_t> incoming;
    size_t read_at = 0;
    int available() const { return static_cast<int>(incoming.size() - read_at); }
    int read() { return read_at < incoming.size() ? incoming[read_at++] : -1; }''')
(output / 'gateway_fixture.inc').write_text(fixture, encoding='utf-8')
queue = between(interfaces, 'bool WifiGatewayReticulumInterface::pollPacket(', 'void WifiGatewayReticulumInterface::stop()')
queue += between(interfaces, 'void WifiGatewayReticulumInterface::enqueueFrame(', 'AutoReticulumInterface::AutoReticulumInterface()')
priority = between(interfaces, 'bool isPriorityRxFrame(', 'bool copyHost(')
(output / 'queue_actual.inc').write_text(priority + queue, encoding='utf-8')
auto_header = between(header, 'class AutoReticulumInterface', 'class ReticulumInterfaceSet')
auto_peer = between(auto_header, '    struct Peer', '    static constexpr size_t kMaxPeers')
auto_access = between(auto_header, '    reticulum::InterfaceAccess access_;', '    sys::RingBuffer<RxPacket, kRxQueueDepth>')
auto_fixture = '''class AutoReticulumInterface {
public:
''' + auto_peer + '''
    std::array<Peer, 6> peers_{};
    int data_socket_ = 1;
    RxPacket rx_scratch_{};
''' + auto_access + '''
    sys::RingBuffer<RxPacket, 8> rx_queue_;
    // Bootstrap/readiness is a collaborator; receiveData and poll are actual.
    AutoReticulumInterface() { assert(access_.configure({})); }
    void maintain() { receiveData(); }
    void receiveData();
    bool pollPacket(RxPacket*);
};
'''
auto_fixture += between(interfaces, 'void AutoReticulumInterface::receiveData()', 'void AutoReticulumInterface::cullPeers(')
auto_fixture += between(interfaces, 'bool AutoReticulumInterface::pollPacket(', 'bool AutoReticulumInterface::owns(')
(output / 'auto_fixture.inc').write_text(auto_fixture, encoding='utf-8')
proof = read('tests/rns_lxmf_interop/proof_admission_probe.cpp').split('int main()')[0]
enum_stub = between(proof, 'namespace chat::reticulum::interfaces', 'namespace screen_runtime')
proof = replace_once(proof, enum_stub, '')
verifier_stub = between(proof, 'struct LxmfIdentity', 'class LxmfAdapter')
verifier = '''struct LxmfIdentity {
    static constexpr size_t kSigPubKeySize = 32, kSignatureSize = 64;
    static bool verify(const uint8_t*, const uint8_t*, const uint8_t*, size_t);
};
'''
verifier += between(identity, 'bool LxmfIdentity::verify(', 'bool LxmfIdentity::deriveSharedSecret(')
proof = replace_once(proof, verifier_stub, verifier)
(output / 'proof_fixture.inc').write_text(proof, encoding='utf-8')
(output / 'proof_gate_actual.inc').write_text(between(adapter, 'bool LxmfAdapter::shouldProcessWifiIngressPacket(', 'bool LxmfAdapter::shouldLogRxDetail('), encoding='utf-8')
# The formal fixture already supplies the collaborator declaration and keeps
# only the ordinary DirectPacket receipt branch of the actual method.
receipt_end = '    if (runtime::PendingPingReceipt* pending'
(output / 'proof_receipt_actual.inc').write_text(between(adapter, 'bool LxmfAdapter::handleProofPacket(', receipt_end) + '    return false;\n}\n', encoding='utf-8')
source_paths = [
    'tests/reticulum_gateway/CMakeLists.txt',
    'platform/esp/arduino_common/src/chat/infra/reticulum/reticulum_interfaces.cpp',
    'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/reticulum/reticulum_interfaces.h',
    'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp',
    'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_identity.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_delivery_attempt_ledger.cpp',
    'modules/core_chat/src/infra/reticulum/reticulum_wire.cpp',
    'modules/core_chat/src/infra/reticulum/interface_access_codec.cpp',
    'platform/esp/arduino_common/src/chat/infra/reticulum/ifac_codec.cpp',
    'tests/reticulum_gateway/test_gateway.cpp', 'tests/rns_lxmf_interop/proof_admission_probe.cpp',
]
source_paths += [path.relative_to(root).as_posix() for path in
                 (root / 'modules/core_chat/src/infra/meshcore/crypto/ed25519').iterdir()
                 if path.is_file() and path.suffix in ('.c', '.h')]
source_paths += [path.relative_to(root).as_posix() for path in (root / 'third_party/rweather_crypto').iterdir()
                 if path.is_file() and path.suffix in ('.h', '.cpp')]
source_paths.append('modules/core_chat/include/chat/infra/meshcore/crypto/ed25519/ed_25519.h')
assert interfaces == read(source_paths[1]) and header == read(source_paths[2])
assert adapter == read(source_paths[3]) and identity == read(source_paths[4])
(output / 'generation_manifest.json').write_text(json.dumps({
    'source_sha256': {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in source_paths},
    'generated_sha256': {path.name: hashlib.sha256(path.read_bytes()).hexdigest() for path in output.glob('*.inc')},
}, indent=2), encoding='utf-8')
