from pathlib import Path
import hashlib
import json
import re
import sys

root, build = map(Path, sys.argv[1:])
source = (root / 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp').read_text(encoding='utf-8')
boundaries = [
    ('bool LxmfAdapter::sendLinkKeepalive(', 'bool LxmfAdapter::sendLinkKeepaliveAck('),
    ('void LxmfAdapter::closeLinkSession(', 'void LxmfAdapter::flushDeferredLinkPayloads('),
    ('void LxmfAdapter::cullLinkSessions()', 'LxmfAdapter::PeerInfo* LxmfAdapter::rememberPeerIdentity(')]
body = ''
for first, last in boundaries:
    start = source.index(first)
    body += source[start:source.index(last, start)]
names = sorted(set(re.findall(r'\bk[A-Z]\w*', body)))
constants = []
for name in names:
    declaration = re.search(r'constexpr (?:uint32_t|size_t) ' + name + r' = [^;]+;', source)
    assert declaration, name
    constants.append(declaration[0])
(build / 'constants.inc').write_text('\n'.join(constants), encoding='utf-8')
(build / 'adapter.inc').write_text(body, encoding='utf-8')
paths = [root / name for name in (
    'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_link_runtime.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_link_manager.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_resource_runtime.cpp',
    'modules/core_chat/src/infra/lxmf/lxmf_delivery_attempt_ledger.cpp',
    'modules/core_chat/src/infra/reticulum/lxst_call_state_machine.cpp',
    'modules/core_chat/include/chat/infra/lxmf/lxmf_runtime_state.h',
    'modules/core_chat/include/chat/infra/lxmf/lxmf_link_manager.h',
    'modules/core_chat/include/chat/infra/lxmf/lxmf_link_runtime.h',
    'modules/core_chat/include/chat/infra/lxmf/lxmf_resource_runtime.h',
    'modules/core_chat/include/chat/infra/lxmf/lxmf_delivery_attempt_ledger.h',
    'tests/rns_lxmf_interop/reference_link_lifecycle.py',
    'tests/rns_lxmf_interop/link_lifecycle/CMakeLists.txt',
    'tests/rns_lxmf_interop/link_lifecycle/generate.py',
    'tests/rns_lxmf_interop/link_lifecycle/lifecycle.cpp')]
(build / 'generation_manifest.json').write_text(json.dumps({
    'source_sha256': {p.relative_to(root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in paths},
    'adapter_sha256': hashlib.sha256(body.encode()).hexdigest()}, indent=2), encoding='utf-8')
