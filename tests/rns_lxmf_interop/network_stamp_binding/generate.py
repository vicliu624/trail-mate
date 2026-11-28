"""Freeze current activation inputs; extract unchanged apply/configure bodies."""
from pathlib import Path
import hashlib
import json
import re
import sys

root, build = [Path(p).resolve() for p in sys.argv[1:3]]
base = 'tests/rns_lxmf_interop/network_stamp_binding/'
chat = 'modules/core_chat/src/infra/'
linux = 'platform/linux/common/src/'
sources = [chat+'lxmf/'+p+'.cpp' for p in ('lxmf_announce_projection','lxmf_destination_registry','lxmf_path_manager',
    'lxmf_transport_runtime','lxmf_wire','lxmf_peer_directory','lxmf_packet_router')]
sources += [chat+'reticulum/'+p+'.cpp' for p in ('reticulum_wire','announce_verifier','path_request_wire','link_handshake_wire')]
sources += [linux+p+'.cpp' for p in ('chat/linux_reticulum_ingress','mesh/linux_reticulum_identity','platform/linux/identity_owner_lease')]
sources += [chat+'meshcore/crypto/ed25519/'+p+'.c' for p in ('keypair','sign','verify','sha512','ge','fe','sc')]
sources += ['third_party/rweather_crypto/'+p+'.cpp' for p in ('SHA256','Hash','Crypto')]
worker = linux+'chat/linux_mesh_worker.cpp'
network = linux+'chat/linux_reticulum_network.cpp'
links = linux+'chat/linux_reticulum_links.cpp'
outgoing = linux+'chat/linux_reticulum_outgoing.cpp'
esp = 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp'
carrier = 'platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/reticulum/reticulum_interfaces.h'
names = sources+[worker,network,links,outgoing,esp,carrier]
names += [p.relative_to(root).as_posix() for p in (root/base).iterdir() if p.is_file()]
directories = [root/p for p in ('modules/core_chat/include','modules/core_sys/include','platform/linux/common/include',
    'platform/esp/arduino_common/include','platform/esp/common/include','modules/core_chat/src/infra/meshcore/crypto/ed25519',
    'modules/core_phone/include','modules/core_gps/include','modules/core_chat/generated','modules/core_chat/third_party/nanopb')]
pending, closure = [root/p for p in names], set()
while pending:
    path = pending.pop().resolve()
    if not path.is_file() or not path.is_relative_to(root): continue
    name = path.relative_to(root).as_posix()
    if name in closure: continue
    closure.add(name)
    if path.suffix not in ('.h','.cpp','.c','.hpp'): continue
    for inc in re.findall(r'^\s*#\s*include\s*[<"]([^>"\n]+)[>"]',path.read_text(encoding='utf-8'),re.M):
        found = next((p/inc for p in [path.parent,*directories] if (p/inc).is_file()),None)
        if found: pending.append(found)
hashes = {p:hashlib.sha256((root/p).read_bytes()).hexdigest() for p in sorted(closure)}
assert all(p in hashes for p in sources)
build.mkdir(parents=True,exist_ok=True)
if '--snapshot' in sys.argv:
    for p,h in hashes.items():
        data = (root/p).read_bytes(); assert hashlib.sha256(data).hexdigest() == h
        out = build/'source'/p; out.parent.mkdir(parents=True,exist_ok=True); out.write_bytes(data)
    assert all(hashlib.sha256((root/p).read_bytes()).hexdigest() == h for p,h in hashes.items())
    (build/'input-freeze.json').write_text(json.dumps({'source_sha256':hashes},indent=2),encoding='utf-8')
    print(json.dumps({'inputs':len(hashes)})); raise SystemExit(0)

def method(path, signature):
    text = (root/path).read_text(encoding='utf-8'); assert text.count(signature) == 1
    start = text.index(signature); opening = text.index('{',start); depth,end = 1,opening+1
    while depth:
        depth += (text[end] == '{')-(text[end] == '}'); end += 1
    return text[start:end]+'\n'

def between(path, first, last):
    text = (root/path).read_text(encoding='utf-8'); assert text.count(first) == 1
    start = text.index(first); return text[start:text.index(last,start)]

def write(name,text):
    (build/name).parent.mkdir(parents=True,exist_ok=True); (build/name).write_text(text,encoding='utf-8')

write('network_configure.inc',method(network,'bool LinuxReticulumNetwork::configure(')+method(network,'void LinuxReticulumNetwork::bindStampPolicyGeneration('))
write('network_owner.inc',method(network,'    void syncStampOwner()'))
write('worker_cleanup.inc',between(worker,'            const auto advance_delivery_generation =', '            LinuxReticulumUpload propagation_upload;')+
    between(worker,'                    // Release the previous generation', '                    const auto modulation'))
# Radio IFAC owner setup lies between configuration selection and stamp binding.
# It is exercised by the actual carrier probe, not this stamp activation fixture.
write('worker_binding.inc',between(worker,'                    auto network_config = settings.network_explicit', '                    const size_t radio_descriptor_count')+
    between(worker,'                    const auto stamp_config = network_config.stamps;', '                    LinuxReticulumLinks::GroupSecrets group_keys;'))
write('worker_queue.inc',method(worker,'void LinuxMeshWorker::applyReticulumNetworkConfig('))
write('envelope.inc',method(links,'bool LinuxReticulumLinks::textFitsTransport(')+method(outgoing,'bool LinuxReticulumLinks::buildTextEnvelope('))
write('fakes/platform/esp/arduino_common/chat/infra/reticulum/reticulum_interfaces.h',
    '#pragma once\n#include <cstdint>\nnamespace chat::reticulum::interfaces {\n'+
    between(carrier,'enum class InterfaceKind','constexpr InterfaceId kLoRaInterfaceId')+'}\n')
runtime = method(esp,'void LxmfAdapter::processRuntime(')
start = runtime.index('    if (network_status.valid)')
write('esp_binding.inc',runtime[start:runtime.index('    const RuntimeBudget budget',start)])
write('sources.cmake','set(BINDING_SOURCES\n'+''.join(f' "{root.as_posix()}/{p}"\n' for p in sources)+')\n')
write('source_dependencies.cmake','set(BINDING_INPUTS\n'+''.join(f' "{root.as_posix()}/{p}"\n' for p in sorted(hashes))+')\n')
write('generation_manifest.json',json.dumps({'source_sha256':hashes},indent=2))
