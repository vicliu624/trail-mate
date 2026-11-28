"""Run the actual shared software owner and independent pinned SDK checks."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from unittest.mock import patch

import LXMF
import RNS
import RNS.Stamps as stamps
from RNS.vendor import umsgpack

from fixtures import fixtures, oracle_source_hashes, require_pinned_oracle, verify_ready


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def linux(path):
    value = str(Path(path).resolve()).replace("\\", "/")
    return "/mnt/" + value[0].lower() + value[2:] if len(value) > 1 and value[1] == ":" else value


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--probe", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--wsl-distribution")
    args = parser.parse_args()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    versions = require_pinned_oracle()
    oracle_before = oracle_source_hashes()
    values = fixtures()
    paths = []
    for value in values:
        path = args.output.parent / (value["name"] + ".fixture.txt")
        path.write_text("\n".join(value[key] for key in ("name", "envelope_hex", "message_hash_hex", "source_hex", "destination_hex")) + "\n", encoding="utf-8")
        paths.append(path)
    (args.output.parent / "official-fixtures.json").write_text(json.dumps(values, indent=2), encoding="utf-8")
    binary_before = sha(args.probe)
    command = ["env", "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1", "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1",
               linux(args.probe), *map(linux, paths)]
    if args.wsl_distribution:
        command = ["wsl", "-d", args.wsl_distribution, "--exec", *command]
    out, err = args.output.with_suffix(".native.stdout.bin"), args.output.with_suffix(".native.stderr.bin")
    with out.open("wb") as stdout, err.open("wb") as stderr:
        child = subprocess.Popen(command, stdout=stdout, stderr=stderr)
        (args.output.parent / "native-start.json").write_text(json.dumps({"pid": child.pid, "argv": command}), encoding="utf-8")
        code = child.wait()
    native = {"pid": child.pid, "argv": command, "exit": code,
              "stdout_sha256": sha(out), "stderr_sha256": sha(err)}
    (args.output.parent / "native-terminal.json").write_text(json.dumps(native, indent=2), encoding="utf-8")
    assert code == 0, native
    raw = err.read_bytes()
    warning = "wsl: 检测到 localhost 代理配置，但未镜像到 WSL。NAT 模式下的 WSL 不支持 localhost 代理。\r\n".encode("utf-16-le")
    assert not raw.replace(warning, b""), raw
    by_name = {value["name"]: value for value in values}
    cases, summary, noncanonical, pacing = [], None, None, None
    for line in out.read_text(encoding="utf-8").splitlines():
        if line.startswith("READY "):
            item = json.loads(line[6:])
            fixture = by_name[item["fixture"]]
            ticket = bytes(16) if item["kind"] == "ticket" else None
            result = verify_ready(fixture, bytes.fromhex(item["envelope_hex"]), item["kind"], ticket=ticket, cost=item["oracle_cost"])
            assert item["envelope_limit"] in (65536, 3145728) and item["capacity"] <= item["envelope_limit"]
            assert item["hash_budget"] == (1024 if item["envelope_limit"] == 65536 else 8192)
            if item["kind"] == "ticket":
                assert item["expanded"] == item["candidates"] == 0
            if item["kind"] == "pow":
                assert item["expanded"] == 3000 and item["candidates"] >= 1
                if item["oracle_cost"] == 0:
                    assert item["candidates"] == 1
                else:
                    # A nonzero-cost, exact first-valid-nonce check binds the
                    # completed job to this canonical hash independently.
                    expected_hash = bytes.fromhex(fixture["message_hash_hex"])
                    workblock = stamps.stamp_workblock(expected_hash, expand_rounds=3000)
                    prefix = hashlib.sha256(workblock)
                    target = stamps.target_from_fp(item["oracle_cost"] * 256)
                    for candidate in range(item["candidates"]):
                        nonce = candidate.to_bytes(32, "big")
                        attempt = prefix.copy()
                        attempt.update(nonce)
                        assert (int.from_bytes(attempt.digest(), "big") <= target) == (candidate == item["candidates"] - 1)
                    assert umsgpack.unpackb(bytes.fromhex(item["envelope_hex"])[96:])[4] == nonce
                    result["official_first_valid_nonce_exact"] = True
            cases.append({**result, "retained_capacity": item["capacity"], "expanded": item["expanded"],
                          "candidates": item["candidates"], "oracle_cost": item["oracle_cost"], "profile_limit": item["envelope_limit"],
                          "hash_budget": item["hash_budget"], "ordinal": len(cases)})
        elif line.startswith("NONCANONICAL "):
            changed = bytes.fromhex(line.split()[1])
            original = bytes.fromhex(by_name["small"]["envelope_hex"])
            assert changed != original and umsgpack.unpackb(changed[96:]) == umsgpack.unpackb(original[96:])
            # Array4 is hashed as received by the official decoder. A fifth
            # field makes it repack first4 canonically; exercise that exact
            # distinction instead of expecting array4 to normalize already.
            with_fifth = bytearray(changed)
            with_fifth[96] = 0x95
            with_fifth.extend(umsgpack.packb(bytes(16)))
            with patch.object(RNS.Reticulum, "get_instance") as get_instance:
                get_instance.return_value.is_blackholed.return_value = False
                decoded = LXMF.LXMessage.unpack_from_bytes(bytes(with_fifth), original_method=LXMF.LXMessage.DIRECT)
            assert decoded.signature_validated and decoded.hash.hex() == by_name["small"]["message_hash_hex"]
            noncanonical = {"official_first4_repack_after_fifth_preserves_signature": True, "unsupported_raw_encoding_refused_by_native": True,
                            "raw_sha256": hashlib.sha256(changed).hexdigest()}
        elif line.startswith("SUMMARY "):
            summary = json.loads(line[8:])
        elif line.startswith("PACING "):
            pacing = json.loads(line[7:])
        else:
            raise AssertionError(line)
    assert len(cases) == 9 and summary and noncanonical and pacing
    assert pacing["elapsed_ms"] < pacing["deadline_ms"] == 45000 and pacing["period_ms"] == 20
    assert pacing["signed_bytes"] + 34 == pacing["ready_bytes"] == pacing["retained_capacity"] == 3145728
    assert summary["sha_context_bytes"] == 128 and summary["envelope_cap"] == 65536
    assert binary_before == sha(args.probe) and oracle_before == oracle_source_hashes()
    report = {"scope": "Actual new shared DeliveryPostageOwner with unchanged SoftwareSha256 and DeliveryStampJob; independent official canonical/signature/ticket/PoW controls",
              "oracle": versions, "oracle_source_sha256": oracle_before, "native": native,
              "native_summary": summary, "official_cases": cases, "noncanonical_control": noncanonical,
              "linux_paced_completion": pacing,
              "binary_sha256": binary_before, "binary_and_oracle_stable": True,
              "stderr": {"raw_bytes": len(raw), "exact_launcher_lines": raw.count(warning), "native_bytes": 0},
              "contract_limits": [
                  "Retained in-place byte immutability is a trusted synchronous callback obligation; owner detects pointer/size/capacity changes. These fake ports preserve bytes; real Preparing/queue consumers need their own proof.",
                  "Ticket provider request generation/token are compared to the supplied current request. They are separate from Job::Binding.generation (fixture37 versus7), not an automatic shared-epoch assertion.",
                  "Only trusted supported canonical signed array4 producers are accepted. Independent canonical hash must match raw dest/source/array4; no general arbitrary MessagePack normalization claim.",
                  "Host layout, deterministic lifecycle and fake move/copy ports are not actual Linux worker/ESP integration, physical memory fit, real caller-chain stack, or all scheduling interleavings."]}
    args.output.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps({"native_exit": code, "checks": summary["checks"], "official_cases": len(cases),
                      "owner_bytes": summary["owner_bytes"], "report": str(args.output)}))


if __name__ == "__main__":
    main()
