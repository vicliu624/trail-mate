"""Bind the native Linux reverse-capacity controls before compilation."""
import hashlib
import json
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parent.parent/'resource_admission'))
from source_manifest import collect_sources

root, build = map(Path, sys.argv[1:])
names = [p.relative_to(root).as_posix() for p in Path(__file__).parent.iterdir() if p.is_file()]
names += [f'modules/core_chat/src/infra/lxmf/{name}.cpp' for name in ('lxmf_resource_runtime', 'lxmf_link_runtime', 'lxmf_link_manager')]
names += ['tests/rns_lxmf_interop/resource_admission/source_manifest.py']
names = collect_sources(root, names, Path(__file__).parent)
(build/'generation_manifest.json').write_text(json.dumps(dict(
    native_repo_root=root.as_posix(), generated_files_sha256={},
    source_sha256={name: hashlib.sha256((root/name).read_bytes()).hexdigest() for name in sorted(set(names))}), indent=2), encoding='utf-8')
