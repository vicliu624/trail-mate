"""Compose read-only G03 actual resource/business fixture with fault hooks."""
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

root, build, peer = map(Path, sys.argv[1:])
build.mkdir(parents=True, exist_ok=True)
owned = root / 'tests/rns_lxmf_interop/esp_consumer_memory'
environment = root / 'tests/rns_lxmf_interop/incoming_durability'
subprocess.run([sys.executable, str(environment / 'generate.py'), str(root), str(build), str(peer)], check=True)
manifest_path = build / 'generation_manifest.json'
manifest = json.loads(manifest_path.read_text())
for name, digest in manifest['generated_files_sha256'].items():
    target = build / name
    if not target.is_file():
        contents = (peer / name).read_bytes()
        assert hashlib.sha256(contents).hexdigest() == digest, name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(contents)
# Independent oracle scripts and ledger-only fixtures are not compiled inputs
# to this target. Their owner can continue them without invalidating our body.
used_environment = {'generate.py', 'incoming.cpp', 'ports.inc', 'business_ports.h',
                    'resource_environment.h', 'pn.cpp', 'CMakeLists.txt'}
manifest['source_sha256'] = {name: digest for name, digest in manifest['source_sha256'].items()
    if not name.startswith('tests/rns_lxmf_interop/incoming_durability/') or Path(name).name in used_environment}
main = (environment / 'incoming.cpp').read_text(encoding='utf-8')
main = '#include "fault_allocator.h"\n' + main
main = main.replace('    try\n    {', '    {', 1)
catch = main.index('    catch (const std::exception& error)')
main = main[:catch] + '}\n'
main = re.sub(r'throw std::runtime_error\([^;\n]+\)', 'std::abort()', main)
control = '            if (operation == "INFO")'
assert main.count(control) == 1
main = main.replace(control, '''            if (operation == "FAULT")
            {
                input >> injection::fail;
                injection::calls = injection::peak_bytes = 0;
                std::cout << "FAULT " << injection::fail << std::endl;
                continue;
            }
''' + control, 1)
first = '            const bool handled = packet.destination_type'
assert main.count(first) == 1
main = main.replace(first, '            injection::active = true;\n' + first, 1)
after = '            // Production runtime also culls completed resource slots.'
assert main.count(after) == 1
main = main.replace(after, '            injection::active = false;\n' + after, 1)
marker = '            std::cout << std::endl;\n        }\n        return 0;'
assert main.count(marker) == 1
main = main.replace(marker, '''            std::cout << " MEM " << injection::calls << ' ' << injection::live_bytes << ' ' << injection::peak_bytes;
''' + marker, 1)
(build / 'incoming_fault.cpp').write_text(main, encoding='utf-8')
pn = (environment / 'pn.cpp').read_text(encoding='utf-8')
pn = '#include "fault_allocator.h"\n' + pn
pn = pn.replace('    try\n    {', '    {', 1)
pn = pn[:pn.index('    catch (const std::exception& error)')] + '}\n'
pn = re.sub(r'throw std::runtime_error\([^;\n]+\)', 'std::abort()', pn)
pn_control = '            if (operation == "INFO")'
assert pn.count(pn_control) == 1
pn = pn.replace(pn_control, '''            if (operation == "FAULT")
            {
                input >> injection::fail;
                injection::calls = injection::peak_bytes = 0;
                std::cout << "FAULT " << injection::fail << std::endl;
                continue;
            }
''' + pn_control, 1)
for call in ('adapter.pumpIncomingReceipts(true);', 'adapter.processPropagationSyncResponse(*session);'):
    pn = pn.replace(call, 'injection::active = true; ' + call + ' injection::active = false;')
state_end = '            std::cout << std::endl;\n            adapter.interfaces_.frames.clear();'
assert pn.count(state_end) == 1
pn = pn.replace(state_end, '''            std::cout << " MEM " << injection::calls << ' ' << injection::live_bytes << ' ' << injection::peak_bytes;
''' + state_end, 1)
(build / 'pn_fault.cpp').write_text(pn, encoding='utf-8')
fixture = (build / 'incoming_fixture.inc').read_text(encoding='utf-8')
# Compose the current peer declarations with the older incoming extension once.
# These are host declarations only; the complete receive/commit bodies below
# remain the current production extracts supplied by the parent generators.
old_identity = '    const uint8_t* identityHash() const { return identity_hash_.data(); }'
assert fixture.count(old_identity) == 1
assert fixture.count('const uint8_t* identityHash() const') == 2
fixture = fixture.replace(old_identity, '', 1)
stub_start = fixture.index('    struct\n    {\n        runtime::PropagationRuntime& state()')
stub_end = fixture.index('    } propagation_client_;', stub_start) + len('    } propagation_client_;')
fixture = fixture[:stub_start] + fixture[stub_end:]
for declaration in (
    '    runtime::IncomingReceiptLedger<24> incoming_receipts_;',
    '    const runtime::IncomingReceiptTransport* active_incoming_receipt_ = nullptr;',
    '    bool* active_incoming_receipt_failed_ = nullptr;',
    '    void releaseIncomingReceipt(const runtime::IncomingReceipt&);'):
    assert fixture.count(declaration) == 2, declaration
    fixture = fixture.replace(declaration, '', 1)
reservation = r'    runtime::IncomingReceiptLedger<24>::Reservation reserveIncomingReceipt\(\s*const MeshIncomingText&, const uint8_t\*, const uint8_t\*, LinkSession\*\);'
fixture, removed = re.subn(reservation, '', fixture, count=1)
assert removed == 1
old_batch = '''bool handlePropagationBatch(LinkSession&, const uint8_t*, size_t)
    {
        throw std::runtime_error("unexpected propagation receive");
    }'''
assert fixture.count(old_batch) == 1
fixture = fixture.replace(old_batch, '''struct ExcludedServerPending
    {
        bool live = false;
        runtime::IncomingReceiptTransport transport;
    } pending_propagation_;
    bool handlePropagationBatch(LinkSession&, const uint8_t*, size_t,
        const runtime::IncomingReceiptTransport* = nullptr, bool* = nullptr,
        runtime::ResourceStorage<uint8_t>* = nullptr, runtime::LinkResourceTransfer* = nullptr)
    { std::abort(); }''', 1)

envelope = (build / 'envelope_actual.inc').read_text(encoding='utf-8')
incoming = (build / 'incoming_actual.inc').read_text(encoding='utf-8')
for name in ('releaseIncomingReceipt', 'reserveIncomingReceipt'):
    match = re.search(r'^.*LxmfAdapter::' + name + r'\(', envelope, re.M)
    assert match, name
    end = envelope.index('\n}', match.end()) + 2
    body = envelope[match.start():end]
    assert body in incoming, 'Duplicate receipt must be the identical production body'
    envelope = envelope[:match.start()] + envelope[end:]

# The peer's broad extraction also contains sender/path/link preparation.
# Those are excluded fail-fast host collaborators for these receive trials,
# not substitute implementations of any tested receive or persistence method.
excluded_egress = ('sendPathRequest', 'sendPathRequestForDestination',
    'ensureOutboundLinkSession', 'prepareLinkRequest', 'sendLinkRequest',
    'flushDeferredLinkPayloads', 'dispatchLxmfPayload', 'sendTextDetailed',
    'sendTextToResolvedPeer', 'sendTextToReticulumDestination')
excluded_bodies = []
for name in excluded_egress:
    match = re.search(r'^.*LxmfAdapter::' + name + r'\(', envelope, re.M)
    assert match, name
    brace = envelope.index('\n{', match.end())
    end = envelope.index('\n}', brace + 2) + 2
    excluded_bodies.append({'name': name, 'sha256': hashlib.sha256(envelope[match.start():end].encode()).hexdigest()})
    if name == 'sendTextToResolvedPeer':
        # This newly split sender helper has no declaration in this fixture.
        envelope = envelope[:match.start()] + envelope[end:]
    else:
        envelope = envelope[:brace] + '\n{ std::abort(); }' + envelope[end:]

# Keep the new optional-ticket observer intact, including full identity binding.
# Its real coordinator remains unbound here; accessing an excluded provider is
# an error, never accepting storage or a second implementation of its policy.
adapter_name = 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp'
adapter_source = (root / adapter_name).read_text(encoding='utf-8')
observer_first = 'void LxmfAdapter::observeVerifiedDeliveryTicket('
observer_start = adapter_source.index(observer_first)
observer = adapter_source[observer_start:adapter_source.index('bool LxmfAdapter::dispatchLxmfPayload(', observer_start)]
envelope += '\n' + observer
observer_ports = '''
    struct ExcludedTicketProvider final : ILxmfTicketProvider
    {
        LxmfTicketAdmission remember(const LxmfDeliveryTicket&, LxmfTicketRequestBinding) override { std::abort(); }
        LxmfTicketAdmission recall(const LxmfTicketKey&, LxmfTicketRequestBinding) override { std::abort(); }
        bool takeResult(LxmfTicketResult&) override { std::abort(); }
        bool advanceGeneration(uint64_t) override { std::abort(); }
    } excluded_ticket_provider_;
    DeliveryTicketCoordinator delivery_tickets_{excluded_ticket_provider_};
    LxmfDeliveryTicket delivery_observed_ticket_;
    void observeVerifiedDeliveryTicket(const PeerInfo&, const EnvelopeView&);
'''
position = fixture.rindex('\n};')
fixture = fixture[:position] + observer_ports + fixture[position:]
scratch_marker = 'uint8_t proof_packet[500]{},'
assert fixture.count(scratch_marker) == 1
fixture = fixture.replace(scratch_marker,
    'uint8_t announce_tx_signed[64]{}, announce_tx_payload[64]{}, proof_packet[500]{},', 1)
fixture = ('#include "chat/infra/reticulum/network_stamp_link_wire.h"\n'
           '#include "chat/infra/lxmf/lxmf_delivery_ticket_fields.h"\n'
           '#include "chat/infra/lxmf/lxmf_ticket_coordinator.h"\n' + fixture)
(build / 'envelope_actual.inc').write_text(envelope, encoding='utf-8')
manifest['consumer_excluded_egress_ports'] = excluded_bodies
manifest['extracted_fragments'].append({'source': adapter_name, 'first': observer_first,
    'last': 'bool LxmfAdapter::dispatchLxmfPayload(', 'sha256': hashlib.sha256(observer.encode()).hexdigest()})
manifest['generated_sha256'] = hashlib.sha256(envelope.encode()).hexdigest()
retained = []
production_sources = [adapter_source,
    (root / 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_identity.cpp').read_text(encoding='utf-8'),
    (root / 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_propagation_client.cpp').read_text(encoding='utf-8')]
for generated, contents in (('envelope_actual.inc', envelope), ('incoming_actual.inc', incoming),
        ('incoming_resource_actual.inc', (build / 'incoming_resource_actual.inc').read_text(encoding='utf-8')),
        ('incoming_pn_client_actual.inc', (build / 'incoming_pn_client_actual.inc').read_text(encoding='utf-8'))):
    for match in re.finditer(r'^.*(?:LxmfAdapter|LxmfIdentity|PropagationClient)::(\w+)\(', contents, re.M):
        if generated == 'envelope_actual.inc' and match.group(1) in excluded_egress:
            continue
        end = contents.index('\n}', match.end()) + 2
        body = contents[match.start():end]
        assert any(body in source for source in production_sources), match.group()
        retained.append({'generated': generated, 'signature': match.group().strip(),
                         'sha256': hashlib.sha256(body.encode()).hexdigest()})
manifest['consumer_retained_production_methods'] = retained
capture = 'frames.emplace_back(data, data + size);'
assert fixture.count(capture) == 1
fixture = fixture.replace(capture, '''const bool previous = injection::active;
            injection::active = false;
            frames.emplace_back(data, data + size);
            injection::active = previous;''', 1)
fixture = re.sub(r'throw std::runtime_error\([^;\n]+\)', 'std::abort()', fixture)
(build / 'incoming_fixture.inc').write_text(fixture, encoding='utf-8')
business = (environment / 'business_ports.h').read_text(encoding='utf-8')
business = re.sub(r'throw std::runtime_error\([^;\n]+\)', 'std::abort()', business)
(build / 'business_ports.h').write_text(business, encoding='utf-8')
allocator = (owned / 'actual.cpp').read_text(encoding='utf-8').split('#include "chat/infra/lxmf/lxmf_consumer_storage.h"', 1)[0]
(build / 'fault_allocator.cpp').write_text(allocator, encoding='utf-8')
cmake = (environment / 'CMakeLists.txt').read_text(encoding='utf-8')
match = re.search(r'add_executable\(esp_incoming_durability\s+incoming\.cpp\s+\$\{PEER_[A-Z_]+\}(.*?)\)\s*\n', cmake, re.S)
assert match, 'Missing actual incoming source-list boundary'
source_block = match.group(1)
(build / 'resource_sources.cmake').write_text('set(CONSUMER_RESOURCE_EXTRA\n' + source_block + ')\n', encoding='utf-8')
for path in owned.iterdir():
    if path.is_file():
        manifest['source_sha256'][path.relative_to(root).as_posix()] = hashlib.sha256(path.read_bytes()).hexdigest()
for name in ('incoming_fault.cpp', 'pn_fault.cpp', 'incoming_fixture.inc', 'envelope_actual.inc', 'business_ports.h', 'fault_allocator.cpp', 'resource_sources.cmake'):
    manifest['generated_files_sha256'][name] = hashlib.sha256((build / name).read_bytes()).hexdigest()
manifest['consumer_fault_ports'] = ['new/nothrow + malloc/free injection around complete actual packet entry',
    'host packet capture allocations excluded', 'fixture throw/catch converted to abort for no-exceptions build',
    'all retained production receive/commit/resource bodies unchanged',
    'excluded outgoing preparation methods abort; server batch collaborator aborts with current signature',
    'ExcludedServerPending holds only inactive cleanup metadata; no server custody or lifecycle coverage',
    'actual ticket observer and coordinator, unbound ticket provider aborts if accessed']
manifest_path.write_text(json.dumps(manifest, indent=2), encoding='utf-8')
