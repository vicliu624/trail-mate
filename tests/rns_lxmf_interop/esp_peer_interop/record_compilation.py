"""Bind the existing peer generation manifest to its actual CMake target inputs."""
import hashlib
import json
from pathlib import Path
import re
import sys

root, build, source_list, include_list = map(lambda value: Path(value).resolve(), sys.argv[1:])
manifest_path = build / 'generation_manifest.json'
manifest = json.loads(manifest_path.read_text())
sources = [Path(value).resolve() for value in source_list.read_text().splitlines() if value]
includes = [Path(value).resolve() for value in include_list.read_text().splitlines() if value]
compiled, seen, pending = [], set(), list(sources)
for path in sources:
    if path.is_relative_to(root):
        compiled.append(path.relative_to(root).as_posix())
    else:
        assert path.is_relative_to(build), path
        compiled.append('@generated/' + path.relative_to(build).as_posix())
while pending:
    path = pending.pop().resolve()
    if path in seen:
        continue
    seen.add(path)
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    if path.is_relative_to(root):
        manifest['source_sha256'][path.relative_to(root).as_posix()] = digest
    else:
        assert path.is_relative_to(build), path
        manifest['generated_files_sha256'][path.relative_to(build).as_posix()] = digest
    for name in re.findall(r'^\s*#\s*include\s*[<"]([^">]+)[">]', path.read_text(encoding='utf-8'), re.M):
        candidate = next((folder / name for folder in (path.parent, *includes) if (folder / name).is_file()), None)
        if candidate is not None and (candidate.resolve().is_relative_to(root) or candidate.resolve().is_relative_to(build)):
            pending.append(candidate)
assert len(compiled) == len(set(compiled))
manifest['compiled_sources'] = sorted(compiled)
manifest['source_sha256'][Path(__file__).resolve().relative_to(root).as_posix()] = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
manifest_path.write_text(json.dumps(manifest, indent=2))
