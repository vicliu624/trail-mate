"""Official validation of stamps emitted by the production asynchronous job."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import RNS.Stamps as stamps

parser = argparse.ArgumentParser()
parser.add_argument("--probe", type=Path, required=True)
parser.add_argument("--output", type=Path, required=True)
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
manifest = json.loads((args.probe.parent / "job_manifest.json").read_text())
def source_hashes():
    return {name: hashlib.sha256((root / name).read_bytes()).hexdigest()
            for name in manifest["source_sha256"]}
assert source_hashes() == manifest["source_sha256"]
process = subprocess.run([str(args.probe.resolve())], capture_output=True, text=True,
    env=dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1", UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1"))
assert process.returncode == 0 and not process.stderr, (process.returncode, process.stderr)
cases = []
for line in process.stdout.splitlines():
    fields = line.split()
    if fields[0] == "STAMP":
        cost, material, stamp = int(fields[1]), bytes.fromhex(fields[2]), bytes.fromhex(fields[3])
        block = stamps.stamp_workblock(material, expand_rounds=3000)
        assert stamps.stamp_valid(stamp, cost / 256, block)
        cases.append({"q8": cost, "message_hash": material.hex(), "stamp": stamp.hex()})
    elif fields[0] == "FSM":
        assert fields == ["FSM", "9"]
    elif fields[0] == "SIZE":
        sizes = list(map(int, fields[1:]))
    else:
        raise AssertionError(line)
assert len(cases) == 2 and source_hashes() == manifest["source_sha256"]
result = {"scope": "production asynchronous job; no actual worker or ESP acceptance",
    "source_revision": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip(),
    "source_sha256": manifest["source_sha256"], "binary_sha256": hashlib.sha256(args.probe.read_bytes()).hexdigest(),
    "exit_code": process.returncode, "stderr": process.stderr, "cases": cases, "job_owner_bytes": sizes,
    "fsm": "9 binding changes, explicit cancellation, exact expiry, UTC expiry, monotonic wrap, entropy/backend failure, unknown/none/zero, 4-round/256-candidate caps"}
args.output.write_text(json.dumps(result, indent=2) + "\n")
print(json.dumps({key: result[key] for key in ("exit_code", "job_owner_bytes", "binary_sha256")}))
