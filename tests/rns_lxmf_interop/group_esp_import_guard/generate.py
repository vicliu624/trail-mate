"""Copy complete atomic-file functions, without changing their bodies."""
import hashlib
import json
from pathlib import Path
import sys

root, build = map(Path, sys.argv[1:])
path = root / 'platform/esp/arduino_common/src/chat/infra/store/fixed_slot_journal.cpp'
source = path.read_text(encoding='utf-8')
parts = []
for signature in ('bool replaceFileAtomically(', 'bool recoverAtomicFile('):
    first = source.index(signature)
    end = source.index('{', first) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    parts.append(source[first:end])
output = '\n'.join(parts) + '\n'
(build / 'atomic_files_actual.inc').write_text(output, encoding='utf-8')
(build / 'generation_manifest.json').write_text(json.dumps({
    'source_sha256': {path.relative_to(root).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()},
    'generated_sha256': {'atomic_files_actual.inc': hashlib.sha256(output.encode()).hexdigest()},
}, indent=2) + '\n', encoding='utf-8')
