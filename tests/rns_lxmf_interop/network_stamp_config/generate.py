"""Snapshot only the configuration source closure and extract real ESP codecs."""
from pathlib import Path
import hashlib
import json
import re
import sys

root, build = [Path(p).resolve() for p in sys.argv[1:3]]
base = 'tests/rns_lxmf_interop/network_stamp_config/'
codec = ['modules/core_sys/src/app/tms_config_codec.cpp', 'modules/core_chat/src/infra/mesh_protocol_utils.cpp',
         'platform/linux/common/src/chat/linux_reticulum_network_store.cpp']
document = ['platform/linux/common/src/app/linux_tms_document.cpp']
document += ['modules/core_chat/third_party/nanopb/'+p+'.c' for p in ('pb_common', 'pb_encode', 'pb_decode')]
document += ['modules/core_chat/generated/meshtastic/'+p+'.pb.cpp' for p in ('localonly', 'module_config', 'config', 'device_ui')]
esp = 'platform/esp/arduino_common/src/app_config_tms_settings_extension.cpp'
runtime = 'platform/esp/arduino_common/src/platform_ui_reticulum_network_config_runtime.cpp'
names = codec+document+[esp, runtime, 'apps/linux_lvgl/tests/reticulum_network_records_test.cpp',
    'tests/reticulum_gateway/test_access_config.cpp', 'apps/linux_lvgl/tests/linux_tms_document_test.cpp']
names += [p.relative_to(root).as_posix() for p in (root/base).iterdir() if p.is_file()]
directories = [root/p for p in ('modules/core_sys/include', 'modules/core_chat/include', 'modules/core_gps/include',
    'modules/core_phone/include', 'platform/linux/common/include', 'platform/esp/arduino_common/include',
    'modules/core_chat/generated', 'modules/core_chat/third_party/nanopb')]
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
    for inc in re.findall(r'^\s*#\s*include\s*[<"]([^>"\n]+)[>"]', path.read_text(encoding='utf-8'), re.M):
        found = next((p/inc for p in [path.parent, *directories] if (p/inc).is_file()), None)
        if found:
            pending.append(found)
hashes = {p: hashlib.sha256((root/p).read_bytes()).hexdigest() for p in sorted(closure)}
assert all(p in hashes for p in codec+document)
build.mkdir(parents=True, exist_ok=True)
if '--snapshot' in sys.argv:
    for name, digest in hashes.items():
        data = (root/name).read_bytes()
        assert hashlib.sha256(data).hexdigest() == digest
        out = build/'source'/name
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_bytes(data)
    assert all(hashlib.sha256((root/p).read_bytes()).hexdigest() == h for p, h in hashes.items())
    (build/'input-freeze.json').write_text(json.dumps({'source_sha256': hashes}, indent=2), encoding='utf-8')
    print(json.dumps({'copied_inputs': len(hashes)}))
    raise SystemExit(0)

def between(path, start, end):
    text = (root/path).read_text(encoding='utf-8')
    assert text.count(start) == 1
    at = text.index(start)
    return text[at:text.index(end, at)]

(build/'network_validation.inc').write_text('#include "chat/domain/reticulum_network_validation.h"\n'+
    between(runtime, 'bool bounded_text(', 'void reset_config(')+between(runtime, 'bool validate_config(', 'void activate('), encoding='utf-8')
(build/'network_tms.inc').write_text('#include "app/reticulum_network_records.h"\n'+
    between(esp, 'constexpr std::size_t kNetworkInterfaceFieldCount', 'struct ParseState')+
    between(esp, 'tms::RecordConsumeResult consume_network_record(', 'bool write_i32_setting('), encoding='utf-8')
condition = between(esp, '    const bool contains_extension_records =', '    if (schema_version == 2U')
(build/'extension_condition.inc').write_text(condition+'    return contains_extension_records;\n', encoding='utf-8')
(build/'sources.cmake').write_text('set(CONFIG_CODEC_SOURCES\n'+''.join(f' "{root.as_posix()}/{p}"\n' for p in codec)+')\n'+
    'set(CONFIG_DOCUMENT_SOURCES\n'+''.join(f' "{root.as_posix()}/{p}"\n' for p in document)+')\n', encoding='utf-8')
(build/'generation_manifest.json').write_text(json.dumps({'source_sha256': hashes}, indent=2), encoding='utf-8')
