import hashlib
import json
from pathlib import Path
import subprocess
import sys

output, root, *inputs = map(Path, sys.argv[1:])
result = {
    "source_revision": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip(),
    "source_sha256": {path.relative_to(root).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs},
}
output.write_text(json.dumps(result, indent=2) + "\n")
