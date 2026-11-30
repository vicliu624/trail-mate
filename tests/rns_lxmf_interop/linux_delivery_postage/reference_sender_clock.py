"""Real worker clock-port regression controls; separate from the nine-group sender."""
import argparse
import ast
import hashlib
import importlib
import importlib.metadata
import json
import os
from pathlib import Path
import subprocess
import types
from unittest.mock import patch

import RNS
from RNS.vendor import umsgpack

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--probe", type=Path, required=True)
parser.add_argument("--output", type=Path, required=True)
parser.add_argument("--source-manifest", type=Path, required=True)
parser.add_argument("--compile-commands", type=Path, required=True)
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
manifest_bytes = args.source_manifest.read_bytes()
manifest = json.loads(manifest_bytes)
assert manifest["eligible_for_replay"] is True
assert root == Path(manifest["source_root"])
assert manifest["source_revision"] == subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip()
assert manifest["source_tree"] == subprocess.check_output(["git", "rev-parse", "HEAD^{tree}"], cwd=root, text=True).strip()


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def artifact(item):
    path = Path(item["path"])
    assert digest(path) == item["sha256"], str(path)
    if "bytes" in item:
        assert path.stat().st_size == item["bytes"], str(path)
    return path


sender = manifest["executables"]["f02_postage_sender"]
assert artifact(sender).resolve() == args.probe.resolve()
assert artifact(manifest["compile_commands"]).resolve() == args.compile_commands.resolve()
assert manifest["runtime_archive"]["target"] == "linux_ratchet_runtime"
for item in (manifest["runtime_archive"], sender["map"]):
    artifact(item)
source_hashes = manifest["source_sha256"]
assert source_hashes == {name: digest(root / name) for name in source_hashes}
helper = root / "tests/rns_lxmf_interop/linux_delivery_postage/reference_sender.py"
helper_hash = digest(helper)
assert source_hashes[helper.relative_to(root).as_posix()] == helper_hash
assert source_hashes[Path(__file__).resolve().relative_to(root).as_posix()] == digest(Path(__file__))
commands = json.loads(args.compile_commands.read_text())
closure = [value for value in commands if any(name in value.get("command", "") for name in
    ("linux_ratchet_runtime.dir", "f02_postage_sender.dir"))]
assert closure and all("-fsanitize=address,undefined" in value["command"] for value in closure)
versions = {name: importlib.metadata.version(name) for name in ("rns", "lxmf", "cryptography")}
assert versions == {"rns": "1.6.0", "lxmf": "1.3.0", "cryptography": "50.0.0"}
identity_module = importlib.import_module("RNS.Identity")
oracle_path = Path(identity_module.__file__)
oracle_hash = digest(oracle_path)
tree = ast.parse(helper.read_text())
# Reuse the exact fixture carrier/native/announce helpers without executing its
# nine-group top-level test. No helper AST or production behavior is rewritten.
selected = [value for value in tree.body if
    isinstance(value, ast.ClassDef) and value.name in ("RNodeCarrier", "Native") or
    isinstance(value, ast.FunctionDef) and value.name in ("packet", "announce", "await_policy")]
assert len(selected) == 5
transcript, runs = [], []
interface = types.SimpleNamespace(HW_MTU=500, reports_phy_stats=False, destination_cost=0)
namespace = dict(args=args, RNS=RNS, umsgpack=umsgpack, os=os, subprocess=subprocess,
    interface=interface, transcript=transcript, runs=runs)
exec(compile(ast.Module(body=selected, type_ignores=[]), str(helper), "exec"), namespace)
Native, announce, await_policy = (namespace[name] for name in ("Native", "announce", "await_policy"))
packet = namespace["packet"]
epoch = 1794441600
runtime = types.SimpleNamespace(is_connected_to_shared_instance=False,
    is_blackholed=lambda identity_hash: False, get_packet_rssi=lambda packet_hash: None,
    get_packet_snr=lambda packet_hash: None, get_packet_q=lambda packet_hash: None)
native_root = args.output.with_suffix(".native")
assert not native_root.exists(), "Preserve the earlier native clock evidence before repeating"
native_root.mkdir(parents=True)
stderr_path = args.output.with_suffix(".stderr.bin")
cases = []
native = None
failure = None
try:
    with stderr_path.open("wb") as errors, \
            patch.object(RNS.Transport, "register_destination", lambda destination: None), \
            patch.object(RNS.Reticulum, "get_instance", return_value=runtime), \
            patch("time.time", return_value=float(epoch)):
        identity = RNS.Identity(create_keys=False)
        assert identity.load_private_key(bytes(range(64)))
        destination = RNS.Destination(identity, RNS.Destination.IN, RNS.Destination.SINGLE, "lxmf", "delivery")
        for control in ("zero_before_begin", "future_seen_before_begin", "expiry_during_work"):
            native = Native(native_root / control, errors)
            native.request("RX " + announce(destination, 3.25).hex())
            state = await_policy(native, destination, 2, 832)
            assert int(state[4]) == epoch, ("Radio ingress bypassed the trusted clock port", state)
            if control == "zero_before_begin":
                native.request("EPOCH 0")
            elif control == "future_seen_before_begin":
                native.request("EPOCH " + str(epoch - 1))
            request = native.request("SEND " + destination.hash.hex() + " " + control.encode().hex())
            assert request[1] == "1"
            message = request[2]
            frames, outcomes = native.poll(100)
            if control == "expiry_during_work":
                assert not any(value.startswith(message + ":3:") for value in outcomes), outcomes
                assert not any(packet(raw).packet_type == RNS.Packet.LINKREQUEST for raw in frames)
                native.request("EPOCH " + str(epoch + 45 * 86400 + 1))
            for _ in range(30):
                if any(value.startswith(message + ":3:") for value in outcomes):
                    break
                received, reported = native.poll(100)
                frames += received
                outcomes += reported
            assert sum(value.startswith(message + ":3:") for value in outcomes) == 1, (control, outcomes)
            assert not any(packet(raw).packet_type == RNS.Packet.LINKREQUEST and
                packet(raw).destination_hash == destination.hash for raw in frames), control
            assert native.request("TAP")[1] == "0", "Invalid clock reached prepared PN encryption"
            stopped = native.stop()
            native = None
            assert not any(value.startswith(message + ":3:") for value in stopped[4:]), stopped
            cases.append({"control": control, "verified_policy": state, "outcomes": outcomes,
                "no_recipient_link_request": True, "prepared_encoder_calls": 0})
except Exception as error:
    failure = repr(error)
finally:
    if native is not None:
        try:
            native.stop()
        except Exception as error:
            failure = failure or repr(error)
            if not native.process.stdin.closed:
                native.process.stdin.close()
            code = native.process.wait()
            runs.append({"exit": code, "cleanup_after_failure": True})
    diagnostics = stderr_path.read_text(errors="replace")
    try:
        assert args.source_manifest.read_bytes() == manifest_bytes
        assert source_hashes == {name: digest(root / name) for name in source_hashes}
        for item in (manifest["runtime_archive"], sender, sender["map"], manifest["compile_commands"]):
            artifact(item)
        assert digest(oracle_path) == oracle_hash
        assert not diagnostics, diagnostics
        stable = True
    except Exception as error:
        stable = False
        failure = failure or repr(error)
    result = {"scope": __doc__, "source_revision": manifest["source_revision"],
        "handoff_sha256": hashlib.sha256(manifest_bytes).hexdigest(), "source_sha256": source_hashes,
        "helper_sha256": helper_hash, "binary_sha256": sender["sha256"], "oracle_sha256": oracle_hash,
        "versions": versions, "cases": cases, "native_runs": runs, "transcript": transcript,
        "stderr": diagnostics, "source_artifacts_oracle_unchanged": stable, "failure": failure,
        "limits": "Actual worker clock admission/cancellation only; nine-group recipient delivery, tickets and ESP remain separate."}
    args.output.write_text(json.dumps(result, indent=2) + "\n")
if failure:
    raise AssertionError(failure)
assert len(cases) == 3
print(json.dumps({"clock_controls": len(cases), "native_runs": len(runs), "all_exits_zero": all(value["exit"] == 0 for value in runs)}))
