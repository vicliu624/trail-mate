"""Freeze a bounded source closure or extract unchanged production guard bodies."""
from pathlib import Path
import hashlib
import json
import re
import sys

root, build = map(Path, sys.argv[1:3])
root, build = root.resolve(), build.resolve()
base = 'tests/rns_lxmf_interop/network_stamp_ingress/'
chat = 'modules/core_chat/src/infra/'
linux = 'platform/linux/common/src/'
esp = 'platform/esp/arduino_common/'
sources = [chat + 'lxmf/' + name + '.cpp' for name in (
    'lxmf_announce_projection', 'lxmf_destination_registry', 'lxmf_path_manager',
    'lxmf_transport_runtime', 'lxmf_wire', 'lxmf_peer_directory', 'lxmf_packet_router')]
sources += [chat + 'reticulum/' + name + '.cpp' for name in ('reticulum_wire', 'announce_verifier', 'path_request_wire', 'link_handshake_wire')]
sources += [chat + 'rnode/rnode_packet_wire.cpp']
sources += [linux + name + '.cpp' for name in ('chat/linux_reticulum_ingress', 'mesh/linux_reticulum_identity', 'platform/linux/identity_owner_lease')]
sources += [esp + 'src/chat/infra/lxmf/lxmf_announce_ingestor.cpp']
ed = chat + 'meshcore/crypto/ed25519/'
sources += [ed + name + '.c' for name in ('keypair', 'sign', 'verify', 'sha512', 'ge', 'fe', 'sc')]
compile_only = [linux + 'chat/' + name + '.cpp' for name in ('linux_reticulum_network', 'linux_reticulum_links')]
adapter = esp + 'src/chat/infra/lxmf/lxmf_adapter.cpp'
identity = esp + 'src/chat/infra/lxmf/lxmf_identity.cpp'
carrier = esp + 'include/platform/esp/arduino_common/chat/infra/reticulum/reticulum_interfaces.h'
links_header = 'platform/linux/common/include/chat/linux_reticulum_links.h'
names = sources + compile_only + [adapter, identity, carrier, links_header]
names += ['tests/rns_lxmf_interop/network_stamps/state.cpp']
names += [p.relative_to(root).as_posix() for p in (root/base).iterdir() if p.is_file()]
directories = [root/p for p in ('modules/core_chat/include', 'modules/core_sys/include',
    'platform/linux/common/include', 'platform/esp/arduino_common/include', 'platform/esp/common/include')]
pending, closure = [root/p for p in names], set()
while pending:
    path = pending.pop().resolve()
    if not path.is_file() or not path.is_relative_to(root):
        continue
    name = path.relative_to(root).as_posix()
    if name in closure:
        continue
    closure.add(name)
    if path.suffix not in ('.cpp', '.h', '.c', '.hpp'):
        continue
    for include in re.findall(r'^\s*#\s*include\s*[<"]([^>"\n]+)[>"]', path.read_text(encoding='utf-8'), re.M):
        candidate = next((p/include for p in [path.parent, *directories] if (p/include).is_file()), None)
        if candidate:
            pending.append(candidate)
hashes = {p: hashlib.sha256((root/p).read_bytes()).hexdigest() for p in sorted(closure)}
assert sources and all(name in hashes for name in sources+compile_only)
build.mkdir(parents=True, exist_ok=True)
if '--snapshot' in sys.argv:
    for name, digest in hashes.items():
        data = (root/name).read_bytes()
        assert hashlib.sha256(data).hexdigest() == digest, name
        out = build/'source'/name
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_bytes(data)
    assert all(hashlib.sha256((root/p).read_bytes()).hexdigest() == digest for p, digest in hashes.items())
    (build/'input-freeze.json').write_text(json.dumps({'source_sha256': hashes}, indent=2), encoding='utf-8')
    print(json.dumps({'files': len(hashes), 'freeze': str(build/'input-freeze.json')}))
    raise SystemExit(0)

def fragment(path, first, last=None):
    text = (root/path).read_text(encoding='utf-8')
    assert text.count(first) == 1, first
    start = text.index(first)
    if last is not None:
        return text[start:text.index(last, start)]
    opening = text.index('{', start)
    depth, end = 1, opening+1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end] + '\n'

def write(name, text):
    (build/name).parent.mkdir(parents=True, exist_ok=True)
    (build/name).write_text(text, encoding='utf-8')

types = fragment(carrier, 'enum class InterfaceKind', 'constexpr InterfaceId kLoRaInterfaceId')
write('fakes/platform/esp/arduino_common/chat/infra/reticulum/reticulum_interfaces.h',
      '#pragma once\n#include <cstdint>\nnamespace chat::reticulum::interfaces {\n'+types+'}\n')
write('fakes/Arduino.h', '#pragma once\nstruct TestConsole { int printf(const char*, ...) { return 0; } };\ninline TestConsole Serial;\n')
write('fakes/esp_heap_caps.h', '#pragma once\n#include <cstddef>\n#define MALLOC_CAP_SPIRAM 1\n#define MALLOC_CAP_8BIT 2\nvoid* heap_caps_malloc(std::size_t, unsigned);\nvoid heap_caps_free(void*);\n')
write('identity.inc', fragment(identity, 'bool LxmfIdentity::verify(', 'bool LxmfIdentity::deriveSharedSecret('))
write('esp_path.inc', fragment(adapter, 'bool LxmfAdapter::handlePathRequestPacket('))
# Guard-prefix probes stop immediately before the first session/link mutation;
# they do not claim to exercise the remaining handshake or UI implementation.
write('esp_link.inc', fragment(adapter, 'bool LxmfAdapter::handleLinkRequestPacket(', '        uint8_t link_id[reticulum::kTruncatedHashSize]')+
      '        ++guard_passed; return true;\n    }\n    return false;\n}\n')
write('linux_link.inc', fragment(compile_only[1], 'bool LinuxReticulumLinks::request(', '    uint8_t id[16];')+
      '    ++guard_passed; return true;\n}\n')
write('linux_link_check.inc', fragment(links_header, '    bool verifyNetworkLinkRequest('))
write('linux_receive.inc', fragment(compile_only[0], '    void receive(const LinuxReticulumTcp::Frame& frame)'))
write('sources.cmake', 'set(INGRESS_SOURCES\n'+''.join(f' "{root.as_posix()}/{p}"\n' for p in sources)+')\n'+
      'set(INGRESS_COMPILE_ONLY\n'+''.join(f' "{root.as_posix()}/{p}"\n' for p in compile_only)+')\n')
write('generation_manifest.json', json.dumps({'source_sha256': hashes}, indent=2))
