"""Record exact production sources used by the isolated postage targets."""
import hashlib
import json
from pathlib import Path
import sys

output, root = Path(sys.argv[1]), Path(sys.argv[2])
output.write_text(json.dumps({"source_sha256": {
    path.relative_to(root).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
    for path in sorted(set(Path(name).resolve() for name in sys.argv[3:]))
}}, indent=2) + "\n", encoding="utf-8")
