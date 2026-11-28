"""Record explicit compiled sources, headers and test inputs at configuration."""
import hashlib
import json
from pathlib import Path
import sys

root, output = map(Path, sys.argv[1:3])
inputs = sorted(set(Path(name).resolve() for name in sys.argv[3:]))
output.write_text(json.dumps({
    'source_sha256': {p.relative_to(root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
                      for p in inputs},
    'sanitizer_scope': 'all eight production C units and the C++ probe; address,undefined; no exclusions',
}, indent=2) + '\n', encoding='utf-8')
