"""Hash this fixture and its real header closure; runtime provenance is separate."""
import hashlib
import json
from pathlib import Path
import re
import sys

root, build = (Path(value).resolve() for value in sys.argv[1:3])
include_roots = [Path(value).resolve() for value in sys.argv[3:]]
include_roots += [root / name for name in ('platform/linux/common/include', 'modules/core_chat/include',
                  'modules/core_sys/include', 'modules/core_mesh/include')]
names = {path.relative_to(root).as_posix() for path in Path(__file__).parent.iterdir()
         if path.is_file() and path.suffix in ('.cpp', '.py', '.txt', '.md')}
names.add('tests/rns_lxmf_interop/reference_linux_incoming_durability.py')
names.add('tests/rns_lxmf_interop/requirements-reference.txt')
pending = list(Path(__file__).parent.glob('*.cpp'))
seen = set()
while pending:
    path = pending.pop().resolve()
    if path in seen:
        continue
    seen.add(path)
    names.add(path.relative_to(root).as_posix())
    for include in re.findall(r'^\s*#\s*include\s*[<"]([^">]+)[">]', path.read_text(encoding='utf-8'), re.MULTILINE):
        for directory in (path.parent, *include_roots):
            candidate = directory / include
            if candidate.is_file() and candidate.resolve().is_relative_to(root):
                pending.append(candidate)
                break
hashes = {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in sorted(names)}
(build / 'generation_manifest.json').write_text(json.dumps({'source_sha256': hashes,
    'scope': 'Fixture/header closure only. A fresh caller-specific runtime archive manifest is mandatory at replay.'}, indent=2), encoding='utf-8')
(build / 'source_dependencies.cmake').write_text('set(LINUX_INCOMING_TEST_INPUTS\n' + ''.join(
    f'  "{(root / name).as_posix()}"\n' for name in hashes) + ')\n', encoding='utf-8')
