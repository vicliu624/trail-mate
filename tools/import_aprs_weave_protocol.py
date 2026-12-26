"""Vendor the user-supplied, toolkit-independent APRS protocol subset."""
from pathlib import Path
import hashlib
import json
import re
import shutil

root = Path(__file__).resolve().parents[1]
source = root.parent / "aprs-weave"
target = root / "third_party/aprs_weave"
sources = ["protocol", "rf_frame", "rf_encode", "position", "mice", "weather", "report", "symbols", "beacon", "symbol_art"]
queue = [f"src/protocol/{name}.cpp" for name in sources]
queue += ["src/protocol/symbol_names.hpp"]
queue += ["src/services/beacon_schedule.cpp"]
seen = {}
while queue:
    relative = queue.pop()
    if relative in seen or relative == "include/weave/core.hpp":
        continue
    path = source / relative
    content = path.read_bytes()
    for include in re.findall(r'#include "(weave/[^"\n]+)"', content.decode("utf-8")):
        queue.append("include/" + include)
    destination = target / relative
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(path, destination)
    seen[relative] = hashlib.sha256(content).hexdigest()
(target/"provenance.json").write_text(json.dumps({"origin":"User-supplied aprs-weave workspace", "files":dict(sorted(seen.items())), "adaptation":"core.hpp is a narrow local valid_message shim; all listed source files are copied unchanged. Linux C++20 only; public radio/APRS contracts remain C++17."},indent=2),encoding="utf-8")
print(f"Vendored {len(seen)} protocol-only files; no sibling runtime/build dependency")
