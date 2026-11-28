"""Configuration provenance for the isolated delivery-stamp prototype."""
import hashlib
import json
from pathlib import Path
import sys

root=Path(__file__).resolve().parents[3]
output=Path(sys.argv[1])
output.write_text(json.dumps({'source_sha256':{
    p.relative_to(root).as_posix():hashlib.sha256(p.read_bytes()).hexdigest()
    for p in sorted(set(Path(n).resolve() for n in sys.argv[2:]))}},indent=2)+'\n')
