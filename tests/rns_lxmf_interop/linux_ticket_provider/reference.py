"""Actual SQLite provider cold processes plus pinned official expiry semantics."""
import argparse
import hashlib
import importlib
import importlib.metadata
import json
import os
from pathlib import Path
import subprocess
import tempfile
from unittest.mock import patch
from LXMF.Storage import LXMFStore

parser = argparse.ArgumentParser()
parser.add_argument("--probe", required=True, type=Path)
parser.add_argument("--scratch", required=True, type=Path)
parser.add_argument("--output", required=True, type=Path)
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
manifest = json.loads((args.probe.parent / "generation_manifest.json").read_text())
def sources():
    return {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in manifest["source_sha256"]}
assert sources() == manifest["source_sha256"]
for name, expected in ("rns", "1.6.0"), ("lxmf", "1.3.0"):
    assert importlib.metadata.version(name) == expected
oracle = importlib.import_module("LXMF.Storage")
oracle_hash = hashlib.sha256(Path(oracle.__file__).read_bytes()).hexdigest()
binary_hash = hashlib.sha256(args.probe.read_bytes()).hexdigest()
environment = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1", UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")
args.scratch.mkdir(parents=True, exist_ok=True)
processes = []
with tempfile.TemporaryDirectory(prefix="ticket-provider-", dir=args.scratch) as directory:
    base = Path(directory)
    for mode, database in (("checks", "checks.sqlite"), ("cold_write", "cold.sqlite"), ("cold_read", "cold.sqlite")):
        process = subprocess.run([str(args.probe.resolve()), mode, str(base / database)],
            capture_output=True, text=True, env=environment)
        entry = {"mode": mode, "exit": process.returncode, "stdout": process.stdout, "stderr": process.stderr}
        processes.append(entry)
        assert process.returncode == 0 and not process.stderr, entry
        entry["summary"] = json.loads(process.stdout)
    official = LXMFStore(str(base / "official.sqlite"))
    destination = b"\x02" * 16
    # Zero bytes are valid ticket bytes; only exact length matters at ingress.
    with patch("time.time", return_value=1000.0):
        assert official.remember_ticket(destination, [1001.25, bytes(16)])
        assert official.get_outbound_ticket(destination) == bytes(16)
    with patch("time.time", return_value=1001.249): assert official.get_outbound_ticket(destination) == bytes(16)
    with patch("time.time", return_value=1001.25): assert official.get_outbound_ticket(destination) is None
    with patch("time.time", return_value=1002.0): assert official.get_outbound_ticket(destination) is None
    official.close()
assert sources() == manifest["source_sha256"]
assert binary_hash == hashlib.sha256(args.probe.read_bytes()).hexdigest()
assert oracle_hash == hashlib.sha256(Path(oracle.__file__).read_bytes()).hexdigest()
result = {"scope": "new provider component only; no authenticated ingress or ticket-based sender",
    "source_revision": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip(),
    "source_sha256": manifest["source_sha256"], "binary_sha256": binary_hash,
    "official_storage_sha256": oracle_hash, "processes": processes,
    "official_strict_expiry_cases": 5, "secret_bytes_logged": False,
    "memory_scope": "fixed owner excludes path allocation, storage thread stack and SQLite/library memory"}
args.output.write_text(json.dumps(result, indent=2) + "\n")
print(json.dumps({"exits": [entry["exit"] for entry in processes],
    "checks": sum(entry["summary"]["checks"] for entry in processes), "binary_sha256": binary_hash}))
