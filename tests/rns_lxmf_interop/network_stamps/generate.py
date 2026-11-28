"""Bind only the actual shared wire/verifier source closure for the audit probe."""
import hashlib
import json
from pathlib import Path
import sys

root, build = map(Path, sys.argv[1:])
sys.path.insert(0, str(root/'tests/rns_lxmf_interop/resource_admission'))
from source_manifest import collect_sources

names = [p.relative_to(root).as_posix() for p in Path(__file__).parent.iterdir() if p.is_file()]
names += [f'modules/core_chat/src/infra/reticulum/{name}.cpp' for name in
          ('reticulum_wire', 'announce_verifier', 'path_request_wire', 'link_handshake_wire')]
names += ['tests/rns_lxmf_interop/resource_admission/source_manifest.py']
names = collect_sources(root, names, Path(__file__).parent)
(build/'generation_manifest.json').write_text(json.dumps(dict(
    source_sha256={name: hashlib.sha256((root/name).read_bytes()).hexdigest() for name in names}), indent=2), encoding='utf-8')
