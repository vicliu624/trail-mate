"""Extract complete production resource handlers, preserving control flow."""
import hashlib
import json
from pathlib import Path
import re
import sys
from source_manifest import collect_sources

root, build = map(Path, sys.argv[1:])
name = 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp'
source = (root / name).read_text(encoding='utf-8')
constants = '\n'.join(re.findall(r'constexpr (?:uint(?:8|32)_t|size_t) kResource(?:Flag\w+|WindowSize|TransferTtlMs|DataPrefixLen|MapHashLen) = [^;]+;', source))
fragments = []
for first, last in (
    ('bool LxmfAdapter::handleLinkResourceAdvertisement(', 'bool LxmfAdapter::handleLinkResourceRequest('),
    ('bool LxmfAdapter::handleLinkResourceHashmapUpdate(', 'bool LxmfAdapter::handleLinkResourceProof('),
):
    start = source.index(first)
    fragments.append(source[start:source.index(last, start)])
# Keep the actual incoming-cancel branch, including its hash length check.
start = source.index('else if (context == static_cast<uint8_t>(reticulum::PacketContext::ResourceIcl))')
cancel = source[start:source.index('else if (context == static_cast<uint8_t>(reticulum::PacketContext::ResourceRcl))', start)]
fragments.append('bool LxmfAdapter::cancel(LinkSession& session, const uint8_t* payload_ptr, size_t payload_len) { bool handled = false, should_prove = false; const auto context = static_cast<uint8_t>(reticulum::PacketContext::ResourceIcl); if (false) {} ' + cancel + ' return handled; }')
generated = constants + '\n' + '\n'.join(fragments)
(build / 'resource_actual.inc').write_text(generated, encoding='utf-8')
names = [name]
names += [p.relative_to(root).as_posix() for p in (root/'modules/core_chat/src/infra/meshcore/crypto/ed25519').iterdir() if p.is_file()]
names += [f'modules/core_chat/src/infra/lxmf/{p}.cpp' for p in ('lxmf_link_manager', 'lxmf_link_runtime', 'lxmf_resource_runtime', 'lxmf_wire')]
names += ['modules/core_chat/src/infra/reticulum/reticulum_wire.cpp', 'modules/core_sys/include/platform/memory/psram_allocator.h']
names += [p.relative_to(root).as_posix() for p in Path(__file__).parent.iterdir() if p.is_file()]
names = collect_sources(root, names, Path(__file__).parent)
(build / 'generation_manifest.json').write_text(json.dumps({
    'native_repo_root': root.as_posix(),
    'source_sha256': {p: hashlib.sha256((root / p).read_bytes()).hexdigest() for p in sorted(set(names))},
    'generated_sha256': hashlib.sha256(generated.encode()).hexdigest(),
    'generated_files_sha256': {'resource_actual.inc': hashlib.sha256(generated.encode()).hexdigest()},
}, indent=2), encoding='utf-8')
