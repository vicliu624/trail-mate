"""Exercise production codec/provider in cold processes and upstream cost parsing."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import LXMF
import RNS.Stamps as stamps
from RNS.vendor import umsgpack

parser = argparse.ArgumentParser()
parser.add_argument("--probe", type=Path, required=True)
parser.add_argument("--output", type=Path, required=True)
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
manifest = json.loads((args.probe.parent / "metadata_manifest.json").read_text())
def source_hashes():
    return {name: hashlib.sha256((root / name).read_bytes()).hexdigest()
            for name in manifest["source_sha256"]}
assert source_hashes() == manifest["source_sha256"]
environment = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1",
                   UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")
transcript = []
def run(*arguments, **kwargs):
    process = subprocess.run([str(args.probe.resolve()), *map(str, arguments)], text=True,
                             capture_output=True, env=environment, **kwargs)
    transcript.append({"arguments": list(map(str, arguments)), "exit": process.returncode,
                       "stdout": process.stdout, "stderr": process.stderr})
    assert process.returncode == 0 and not process.stderr, transcript[-1]
    return process.stdout
values = [[], [None], [b"peer", None], [b"peer", 0], [b"peer", 3],
          [b"peer", 3, None, 3.25], [None, None, None, 1.1],
          [b"peer", 7, None, None], [b"peer", 7, None, True],
          [b"peer", 1, None, -1], [b"peer", 1, None, 101],
          [b"peer", 1, None, 0.001953125], [b"peer", 1, None, 0.0],
          [b"peer", "unsupported legacy", None, 3.25], [b"peer", True, None, 2.5]]
encoded = [b"", b"Legacy peer"] + [umsgpack.packb(value) for value in values]
replies = run("cost", input="\n".join(value.hex() for value in encoded) + "\n").splitlines()
assert len(replies) == len(encoded)
for wire, reply in zip(encoded, replies):
    cost = LXMF.stamp_cost_from_app_data(wire)
    expected = (1, 1, 0, 1500) if cost is None else (1, 2, stamps.cost_to_fp(cost), 1500)
    assert tuple(map(int, reply.split())) == expected, (wire.hex(), reply, expected)
invalid = [b"\x92", umsgpack.packb([b"peer", True]), umsgpack.packb([b"peer", float("nan")]),
           umsgpack.packb([b"peer", None]) + b"\x00"]
for reply in run("cost", input="\n".join(value.hex() for value in invalid) + "\n").splitlines():
    assert reply == "0 0 0 0", reply
with tempfile.TemporaryDirectory(prefix="f02-postage-") as temp:
    path = Path(temp) / "peers.bin"
    run("write", path)
    assert path.read_bytes()[4] == 3
    saved = hashlib.sha256(path.read_bytes()).hexdigest()
    run("read", path)
assert source_hashes() == manifest["source_sha256"]
result = {"scope": "actual LinuxPeerDirectory provider and core codec with test file blob port; no worker acceptance",
          "source_revision": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip(),
          "source_sha256": manifest["source_sha256"], "binary_sha256": hashlib.sha256(args.probe.read_bytes()).hexdigest(),
          "cost_cases": len(encoded) + len(invalid), "v3_blob_sha256": saved, "processes": transcript}
args.output.write_text(json.dumps(result, indent=2) + "\n")
print(json.dumps({"cost_cases": result["cost_cases"], "process_exits": [item["exit"] for item in transcript],
                  "binary_sha256": result["binary_sha256"]}))
