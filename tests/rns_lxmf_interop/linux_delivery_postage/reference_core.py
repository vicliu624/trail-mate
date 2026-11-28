"""Compare production streaming primitives to installed, pinned upstream RNS."""
import argparse
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path
import subprocess
import RNS.Stamps as stamps

parser = argparse.ArgumentParser()
parser.add_argument("--probe", type=Path, required=True)
parser.add_argument("--output", type=Path, required=True)
parser.add_argument("--manifest", default="core_manifest.json")
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
manifest = json.loads((args.probe.parent / args.manifest).read_text())
def source_hashes():
    return {name: hashlib.sha256((root / name).read_bytes()).hexdigest()
            for name in manifest["source_sha256"]}
assert source_hashes() == manifest["source_sha256"]
for name, version in (line.split("==") for line in
        (Path(__file__).parent.parent / "requirements-reference.txt").read_text().splitlines()
        if line.strip() and not line.startswith("#")):
    assert importlib.metadata.version(name) == version
assert stamps.WORKBLOCK_EXPAND_ROUNDS == 3000
assert hashlib.sha256(",".join(map(str, stamps.TAB)).encode()).hexdigest() == stamps.TAB_DIGEST
oracle_path = Path(stamps.__file__)
oracle_hash = hashlib.sha256(oracle_path.read_bytes()).hexdigest()
environment = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1",
                   UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")
process = subprocess.run([str(args.probe.resolve())], text=True, capture_output=True, env=environment)
assert process.returncode == 0, (process.returncode, process.stderr)
blocks = {}
checks = 0
sizes = None
pn_size = None
for line in process.stdout.splitlines():
    fields = line.split()
    if fields[0] == "INPUT":
        assert fields[1] == hashlib.sha256(b"abc").hexdigest()
    elif fields[0] in ("PREFIX", "NONCE"):
        sample, rounds, index = map(int, fields[1:4])
        key = sample, rounds
        if key not in blocks:
            material = bytes((255 - i * 7) % 256 if sample else i for i in range(32))
            blocks[key] = stamps.stamp_workblock(material, expand_rounds=rounds)
        block = blocks[key]
        if fields[0] == "PREFIX":
            expected = hashlib.sha256(block[:index * 256]).hexdigest()
        else:
            nonce = bytes((index * 67 + i) % 256 for i in range(32))
            expected = hashlib.sha256(block + nonce).hexdigest()
        assert fields[4] == expected, line
    elif fields[0] == "TARGET":
        cost = int(fields[1])
        expected = min(stamps.target_from_fp(cost), (1 << 256) - 1)
        assert int(fields[2], 16) == expected, line
    elif fields[0] == "SIZE":
        sizes = list(map(int, fields[1:]))
    elif fields[0] == "PN_SIZE":
        pn_size = int(fields[1])
        assert pn_size <= 1024
    else:
        raise AssertionError(line)
    checks += 1
assert checks == 25627 + (pn_size is not None), checks
assert source_hashes() == manifest["source_sha256"]
assert hashlib.sha256(oracle_path.read_bytes()).hexdigest() == oracle_hash
result = {"scope": "production shared streaming core only; no sender or ESP acceptance",
          "source_revision": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip(),
          "checks": checks, "exit_code": process.returncode, "sanitizer_stderr": process.stderr,
          "source_sha256": manifest["source_sha256"], "oracle_sha256": {str(oracle_path): oracle_hash},
          "binary_sha256": hashlib.sha256(args.probe.read_bytes()).hexdigest(),
          "work_and_context_bytes": sizes, "pn_validator_bytes": pn_size}
args.output.parent.mkdir(parents=True, exist_ok=True)
args.output.write_text(json.dumps(result, indent=2) + "\n")
print(json.dumps({key: result[key] for key in ("checks", "exit_code", "work_and_context_bytes", "binary_sha256")}))
