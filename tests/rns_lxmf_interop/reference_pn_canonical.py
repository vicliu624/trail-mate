"""Pinned official PN postage differential; no Reticulum instance or network I/O."""
import argparse
import hashlib
import importlib
import importlib.metadata
import json
import os
from pathlib import Path
import subprocess


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--probe", required=True)
    parser.add_argument("--probe-local-file", type=Path)
    parser.add_argument("--wsl-distribution")
    parser.add_argument("--source-revision", required=True)
    parser.add_argument("--backend", choices=("linux", "software"), default="linux")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    for line in (Path(__file__).parent / "requirements-reference.txt").read_text().splitlines():
        if line and not line.startswith("#"):
            name, version = line.split("==")
            assert importlib.metadata.version(name) == version, line
    pn = importlib.import_module("LXMF.LXStamper")
    stamps = importlib.import_module("RNS.Stamps")
    message = importlib.import_module("LXMF.LXMessage").LXMessage
    assert pn.WORKBLOCK_EXPAND_ROUNDS_PN == 1000 and pn.STAMP_SIZE == 32
    assert message.LXMF_OVERHEAD == 112
    modules = {name: importlib.import_module(name) for name in (
        "LXMF.LXStamper", "LXMF.LXMessage", "RNS.Stamps", "RNS.Cryptography.HKDF", "RNS.Cryptography.HMAC")}
    oracle_before = {name: sha(Path(module.__file__)) for name, module in modules.items()}
    source_paths = [root / "modules/core_chat/include/chat/infra/lxmf" / name for name in (
        "lxmf_propagation_postage.h", "lxmf_stamp_work.h", "lxmf_stamp_target.h")]
    source_paths += [root / "platform/linux/common/include/chat/linux_postage_sha256.h",
                     Path(__file__), Path(__file__).parent / "pn_canonical/probe.cpp",
                     Path(__file__).parent / "pn_canonical/CMakeLists.txt"]
    if args.backend == "software":
        source_paths += [root / "modules/core_chat/include/chat/infra/lxmf/lxmf_postage_sha256.h"]
        source_paths += [root / "third_party/rweather_crypto" / name for name in (
            "SHA256.cpp", "Hash.cpp", "Crypto.cpp", "SHA256.h", "Hash.h", "Crypto.h",
            "utility/RotateUtil.h", "utility/EndianUtil.h", "utility/ProgMemUtil.h")]
    before = {str(path.relative_to(root)): sha(path) for path in source_paths}
    local_probe = args.probe_local_file or Path(args.probe)
    binary_before = sha(local_probe)
    cases = []

    def add(name, raw, cost_q8, cap=65536):
        verdict = pn.validate_pn_stamp(raw, cost_q8 / 256)
        canonical = verdict[1]
        expected = canonical is not None and len(raw) <= cap
        cases.append({"name": name, "raw": raw, "cost_q8": cost_q8, "cap": cap,
                      "expected": expected, "canonical": canonical})

    def opaque(size, seed):
        return b"".join(hashlib.sha256(f"{seed}:{index}".encode()).digest()
                        for index in range((size + 31) // 32))[:size]

    # Real upstream generation, including fractional Q8 values. No high-cost
    # brute force or pressure test; the largest generated target is four bits.
    for index, cost in enumerate((0, 1, 128, 256, 513, 1024)):
        canonical = opaque((113, 114, 160, 512, 4096, 65504)[index], index)
        transient = hashlib.sha256(canonical).digest()
        stamp, _ = pn.generate_stamp(transient, cost / 256, expand_rounds=1000)
        assert stamp is not None and len(stamp) == 32
        raw = canonical + stamp
        add(f"official_generated_q8_{cost}", raw, cost)
        if cost == 1024:
            second, _ = pn.generate_stamp(transient, cost / 256, expand_rounds=1000)
            assert second is not None and second != stamp
            add("same_canonical_second_valid_postage", canonical + second, cost)
        if cost == 0:
            add("exact_minimum_rejected", opaque(112, 500) + stamp, 0)
            add("below_minimum_rejected", opaque(111, 501) + stamp, 0)
        if cost == 256:
            # Choose oracle-rejected mutations deterministically; at low costs a
            # random mutation may legitimately remain valid postage.
            for label, mutate in (
                ("postage_mutation", lambda value, i: value[:-1] + bytes([i])),
                ("canonical_mutation", lambda value, i: bytes([i]) + value[1:]),
            ):
                for byte in range(256):
                    altered = mutate(raw, byte)
                    if pn.validate_pn_stamp(altered, cost / 256)[0] is None:
                        add(label, altered, cost)
                        break
                else:
                    raise AssertionError(label)
        if len(raw) == 65536:
            add("caller_cap_rejected", raw, cost, 65535)
    add("one_byte_over_hard_cap", opaque(65505, 777) + bytes(32), 0)
    add("missing_suffix_short_input", opaque(113, 778), 0)
    zero_canonical = opaque(113, 779)
    for name, suffix in (("zero_nonce_all_zero", bytes(32)), ("zero_nonce_all_ff", bytes([255]) * 32)):
        add(name, zero_canonical + suffix, 0)
    add("zero_maximum_input", opaque(65504, 780) + bytes(32), 0)
    # Wrong profile must not be inferred by arbitrary tail stripping. The normal
    # core target accepts this as opaque data at cost0 only when shape permits;
    # legacy/profile and ownership controls belong to the native FSM cases.
    command = [args.probe]
    if args.wsl_distribution:
        command = ["wsl", "-d", args.wsl_distribution, "--exec", "env",
                   "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1", "UBSAN_OPTIONS=halt_on_error=1", args.probe]
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1", UBSAN_OPTIONS="halt_on_error=1")
    process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
    input_text = "".join(f"CHECK {case['cost_q8']} {case['cap']} {case['raw'].hex()}\n" for case in cases)
    stdout_raw, stderr_raw = process.communicate(input_text.encode("ascii"))
    stdout = stdout_raw.decode("utf-8")
    stderr = stderr_raw.decode("utf-8", errors="replace")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.with_suffix(".stderr.bin").write_bytes(stderr_raw)
    args.output.with_suffix(".stdout.bin").write_bytes(stdout_raw)
    assert process.returncode == 0, (process.returncode, stderr)
    assert not any(marker in stderr_raw for marker in (b"ERROR: AddressSanitizer", b"runtime error:", b"LeakSanitizer")), stderr
    results = [json.loads(line) for line in stdout.splitlines() if line.startswith("{")]
    assert len(results) == len(cases), stdout
    report_cases = []
    for case, observed in zip(cases, results):
        assert (observed["status"] == "Validated") == case["expected"], (case["name"], observed)
        if case["expected"]:
            canonical = case["canonical"]
            assert observed["transient"] == hashlib.sha256(canonical).hexdigest()
            assert observed["payload_hash"] == hashlib.sha256(canonical).hexdigest()
            assert observed["destination"] == canonical[:16].hex()
            assert observed["canonical_size"] == len(canonical)
            # Upstream computes a workblock even at zero. This production API
            # needs its acceptance predicate/metadata, and omits that redundant
            # work only for an explicit trusted zero-cost policy.
            assert observed["expanded"] == (0 if case["cost_q8"] == 0 else 1000)
            assert observed["input_unchanged"]
            assert observed["max_input_step"] <= 1024 and observed["max_round_step"] <= 4
            if case["cost_q8"] == 0:
                assert observed["max_round_step"] == 0
                assert observed["polls"] <= (len(canonical) + 1023) // 1024
        report_cases.append({"name": case["name"], "expected_valid": case["expected"], "observed": observed,
                             "raw_sha256": hashlib.sha256(case["raw"]).hexdigest()})
    after = {str(path.relative_to(root)): sha(path) for path in source_paths}
    assert before == after and binary_before == sha(local_probe), "Source/binary drift"
    assert oracle_before == {name: sha(Path(module.__file__)) for name, module in modules.items()}, "Oracle drift"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps({"scope": "PN production canonical validator only; real server consumer acceptance is separate",
        "backend": args.backend, "zero_cost_optimization": "Predicate-equivalent; upstream still expands and returns a stamp value",
        "source_revision": args.source_revision, "source_sha256": before, "binary_sha256": binary_before,
        "oracle_sha256": oracle_before, "process_exit": process.returncode, "stderr": stderr,
        "stderr_raw_sha256": hashlib.sha256(stderr_raw).hexdigest(), "stderr_bytes": len(stderr_raw),
        "passed": len(cases), "cases": report_cases}, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"passed": len(cases), "native_exit": process.returncode, "source_binary_stable": True}))


if __name__ == "__main__":
    main()
