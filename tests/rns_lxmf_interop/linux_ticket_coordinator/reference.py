import argparse
import hashlib
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--probe", type=Path, required=True)
parser.add_argument("--output", type=Path, required=True)
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
manifest = json.loads((args.probe.parent / "generation_manifest.json").read_text())
sources = dict(manifest["source_sha256"])
external = {}
deps = []
for dep in (args.probe.parent / "CMakeFiles/f02_ticket_coordinator.dir").rglob("*.o.d"):
    deps.append({"path": str(dep), "sha256": hashlib.sha256(dep.read_bytes()).hexdigest()})
    for name in shlex.split(dep.read_text().replace("\\\n", " ").split(": ", 1)[1]):
        path = Path(name).resolve()
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        if path.is_relative_to(root): sources[path.relative_to(root).as_posix()] = digest
        else: external[str(path)] = digest
assert len(deps) == 2
assert sources == {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in sources}
binary = hashlib.sha256(args.probe.read_bytes()).hexdigest()
commands_path = args.probe.parent / "compile_commands.json"
commands = json.loads(commands_path.read_text())
commands_hash = hashlib.sha256(commands_path.read_bytes()).hexdigest()
assert len(commands) == 2 and all("-fsanitize=address,undefined" in value["command"] for value in commands)
runs = []
with tempfile.TemporaryDirectory(prefix="f02-ticket-coordinator-") as temporary:
    database = Path(temporary) / "tickets.sqlite"
    for mode in ("checks", "write", "read"):
        process = subprocess.run([str(args.probe.resolve()), mode, str(database)], capture_output=True, text=True,
            env=dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1",
                UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1"))
        runs.append({"mode": mode, "exit": process.returncode, "stdout": process.stdout, "stderr": process.stderr})
        args.output.write_text(json.dumps({"runs": runs}, indent=2) + "\n")
        assert process.returncode == 0 and not process.stderr, runs[-1]
        runs[-1]["summary"] = json.loads(process.stdout)
assert sources == {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in sources}
assert external == {name: hashlib.sha256(Path(name).read_bytes()).hexdigest() for name in external}
assert binary == hashlib.sha256(args.probe.read_bytes()).hexdigest()
assert commands_hash == hashlib.sha256(commands_path.read_bytes()).hexdigest()
result = {"scope": "Isolated ticket selection coordinator and real SQLite cold recall; no authenticated observer or actual sender",
    "source_revision": manifest["source_revision"], "source_sha256": sources, "external_header_sha256": external,
    "binary_sha256": binary, "compile_commands_sha256": commands_hash, "compile_commands": commands,
    "actual_dependencies": deps, "runs": runs, "ticket_bytes_logged": False,
    "limits": "Port scripts cover hostile/stale ordering; cold processes use real SQLite. No common runtime, ESP fit, live ingress or enforcement acceptance."}
args.output.write_text(json.dumps(result, indent=2) + "\n")
print(json.dumps({"checks": sum(value["summary"]["checks"] for value in runs), "native_processes": len(runs), "all_exit_zero": True}))
