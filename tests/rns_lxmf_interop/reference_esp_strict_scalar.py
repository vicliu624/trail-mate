"""Fresh official S<L controls at the complete actual ESP message/announce entries.

This ordinary correctness regression does not run the crypto-only native suite.
Its carrier, clock and blob storage are the existing ESP probe environment ports.
"""
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile

from esp_peer_interop.reference_support import configure

ORDER = 2**252 + 27742317777372353535851937790883648493


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def local_path(value):
    if os.name == "nt" and value.startswith("/mnt/") and len(value) > 6 and value[6] == "/":
        value = value[5].upper() + ":" + value[6:]
    return Path(value)


def build_provenance(run):
    """Read exact target recipes/objects; never configure, compile or link."""
    binary = run.binary.resolve()
    manifest_path = (Path(run.args.generation_manifest) if run.args.generation_manifest
                     else binary.parent / "generation_manifest.json").resolve()
    assert manifest_path.parent == binary.parent, "Use the binary's own generation manifest"
    assert local_path(run.args.probe).resolve() == binary, "Executed and hashed probes differ"
    catalog = next((parent / "compile_commands.json" for parent in (binary.parent, binary.parent.parent)
                    if (parent / "compile_commands.json").is_file()), None)
    assert catalog is not None, "Configure with CMAKE_EXPORT_COMPILE_COMMANDS=ON"
    entries, objects, dependencies = [], {}, {}
    source_root = run.root.resolve()
    for entry in json.loads(catalog.read_text(encoding="utf-8")):
        tokens = entry.get("arguments") or shlex.split(entry["command"])
        if "CMakeFiles/esp_envelope.dir/" not in " ".join(tokens).replace("\\", "/"):
            continue
        assert not any(token.startswith("@") for token in tokens), "Unexpanded compiler response file"
        sanitizers = {value for token in tokens if token.startswith("-fsanitize=")
                      for value in token.split("=", 1)[1].split(",")}
        assert {"address", "undefined"} <= sanitizers, entry["file"]
        assert not any(token.startswith("-fno-sanitize=") for token in tokens), entry["file"]
        assert "-UNDEBUG" in tokens and "-fno-omit-frame-pointer" in tokens, entry["file"]
        directory = local_path(entry["directory"])
        source = local_path(entry["file"])
        if not source.is_absolute():
            source = directory / source
        source = source.resolve()
        if source.is_relative_to(source_root):
            name = source.relative_to(source_root).as_posix()
        else:
            assert source.is_relative_to(binary.parent), "Foreign generated translation unit"
            generated_name = source.relative_to(binary.parent).as_posix()
            assert generated_name in run.manifest["generated_files_sha256"], generated_name
            assert sha(source) == run.manifest["generated_files_sha256"][generated_name], generated_name
            name = "@generated/" + generated_name
        assert name in run.manifest["compiled_sources"], "Foreign target translation unit: " + name
        object_path = (directory / local_path(tokens[tokens.index("-o") + 1])).resolve()
        assert object_path.is_relative_to(binary.parent.parent), "Foreign object output"
        include_dirs = [source.parent]
        for index, token in enumerate(tokens):
            if token in ("-I", "-isystem", "-iquote"):
                include_dirs.append((directory / local_path(tokens[index + 1])).resolve())
            elif token.startswith("-I") and len(token) > 2:
                include_dirs.append((directory / local_path(token[2:])).resolve())
        pending, seen = [source], set()
        while pending:
            dependency = pending.pop().resolve()
            if dependency in seen:
                continue
            seen.add(dependency)
            if dependency.is_relative_to(source_root):
                key = dependency.relative_to(source_root).as_posix()
                assert key in run.before, "Unbound repository dependency: " + key
            elif dependency.is_relative_to(binary.parent):
                key = dependency.relative_to(binary.parent).as_posix()
                assert key in run.manifest["generated_files_sha256"], "Unbound generated dependency: " + key
                assert sha(dependency) == run.manifest["generated_files_sha256"][key], key
            else:
                raise AssertionError("Unbound generated dependency: " + str(dependency))
            dependencies[str(dependency)] = sha(dependency)
            for included in re.findall(r'^\s*#\s*include\s*[<"]([^">]+)[">]', dependency.read_text(encoding="utf-8"), re.MULTILINE):
                candidate = next((folder / included for folder in (dependency.parent, *include_dirs)
                                  if (folder / included).is_file()), None)
                if candidate is not None and (candidate.resolve().is_relative_to(source_root)
                                               or candidate.resolve().is_relative_to(binary.parent)):
                    pending.append(candidate)
        dependency_mtime = max(path.stat().st_mtime_ns for path in seen)
        assert object_path.stat().st_mtime_ns >= dependency_mtime, "Stale object: " + str(object_path)
        assert binary.stat().st_mtime_ns >= object_path.stat().st_mtime_ns, "Stale executable"
        assert str(object_path) not in objects, "Duplicate target object"
        objects[str(object_path)] = sha(object_path)
        entries.append({**entry, "source_relative": name, "object": str(object_path),
                        "object_mtime_ns": object_path.stat().st_mtime_ns,
                        "dependency_max_mtime_ns": dependency_mtime,
                        "binary_mtime_ns": binary.stat().st_mtime_ns,
                        "dependency_sha256": {str(path): dependencies[str(path)] for path in sorted(seen)}})
    assert len(entries) == len(run.manifest["compiled_sources"]), "Missing target translation units"
    assert {entry["source_relative"] for entry in entries} == set(run.manifest["compiled_sources"])
    verifier = "modules/core_chat/src/infra/meshcore/crypto/ed25519/verify.c"
    assert verifier in {entry["source_relative"] for entry in entries}, "Actual ESP C verifier is absent"
    link_recipe = binary.parent / "CMakeFiles/esp_envelope.dir/link.txt"
    if not link_recipe.is_file():
        link_recipe = catalog.parent / "build.ninja"
    assert link_recipe.is_file(), "Missing native link recipe"
    recipe = link_recipe.read_text(encoding="utf-8")
    if link_recipe.name == "build.ninja":
        target = binary.relative_to(catalog.parent).as_posix().replace(" ", "$ ")
        stanza = re.search(r"^build " + re.escape(target) + r": [^\n]*EXECUTABLE_LINKER[^\n]*\n(.*?)(?=^build |\Z)",
                           recipe, re.MULTILINE | re.DOTALL)
        assert stanza, "Missing ESP executable link stanza"
        recipe = stanza.group()
    assert "-fsanitize=address,undefined" in recipe and "-fno-sanitize=" not in recipe
    files = {str(path): sha(path) for path in (catalog, manifest_path, link_recipe, binary)}
    return {"compile_commands": entries, "compile_commands_sha256": sha(catalog),
            "object_sha256": objects, "dependency_sha256": dependencies,
            "build_files_sha256": files, "verifier_sha256": run.before[verifier]}


def official_expectations(corpus, RNS, LXMF):
    """Revalidate producer bytes and the exact fourteen-case control matrix."""
    cases = corpus["cases"]
    expected = {label + "_" + mode + "_" + shape for label in ("canonical", "S_plus_L")
                for mode in ("known", "link", "group") for shape in ("full", "tail")}
    expected |= {"canonical_announce", "S_plus_L_announce"}
    assert len(cases) == 14 and {case["name"] for case in cases} == expected
    canonical = bytes.fromhex(next(case["wire"] for case in cases if case["name"] == "canonical_known_full"))
    canonical_announce = bytes.fromhex(next(case["wire"] for case in cases if case["name"] == "canonical_announce"))
    result = []
    for case in cases:
        wire = bytes.fromhex(case["wire"])
        valid = case["name"].startswith("canonical_")
        if case["kind"] == "envelope":
            mode = case["name"].split("_")[-2]
            tokens = case["command"].split()
            assert len(tokens) == 5 and tokens[0] == mode
            public = bytes.fromhex(tokens[1])
            author = RNS.Identity(create_keys=False)
            assert author.load_public_key(public)
            destination = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, "lxmf", "delivery")
            assert destination.hash == wire[16:32] == bytes.fromhex(tokens[2])
            assert bytes.fromhex(tokens[3]) == wire[:16]
            assert bytes.fromhex(tokens[4]) == (wire[16:] if case["name"].endswith("_tail") else wire)
            RNS.Identity.remember(bytes(32), destination.hash, public)
            message = LXMF.LXMessage.unpack_from_bytes(wire)
            assert message.signature_validated == valid == case["upstream_signature_valid"] == case["expected_queue"]
            scalar = int.from_bytes(wire[64:96], "little")
            assert wire[:64] == canonical[:64] and wire[96:] == canonical[96:]
            assert scalar == int.from_bytes(canonical[64:96], "little") + (0 if valid else ORDER)
            assert (scalar < ORDER) == valid
            result.append({**case, "command": case["command"], "expected_hash": message.hash.hex(),
                           "expected_text": message.content.decode("utf-8"), "author_public": public.hex(),
                           "conversation_destination": (wire[:16] if mode == "group" else destination.hash).hex()})
        else:
            assert case["kind"] == "announce" and case["name"].endswith("_announce")
            packet = RNS.Packet(None, wire)
            assert packet.unpack() and bool(RNS.Identity.validate_announce(packet)) == valid
            assert valid == case["expected_accept"] == case["upstream_announce_valid"]
            offset = len(wire) - len(packet.data) + 64 + 10 + 10 + 32
            assert wire[:offset] == canonical_announce[:offset] and wire[offset + 32:] == canonical_announce[offset + 32:]
            assert int.from_bytes(wire[offset:offset + 32], "little") == int.from_bytes(canonical_announce[offset:offset + 32], "little") + (0 if valid else ORDER)
            result.append({**case, "command": "announce_only " + wire.hex(),
                           "expected_destination": packet.destination_hash.hex(), "expected_public": packet.data[:64].hex()})
    return result


def observe(case, line):
    fields = line.split()
    valid = case["name"].startswith("canonical_")
    if case["kind"] == "envelope":
        assert len(fields) == 13, fields
        assert all(fields[index] in ("0", "1") for index in (0, 1, 2, 3, 4, 11)), fields
        names = ("transport_consumed", "awaiting_application_commit", "queued", "source_unverified", "encrypted")
        observed = {name: fields[index] == "1" for index, name in enumerate(names)}
        observed.update(out_hash=fields[5], queued_hash=fields[6], conversation_destination=fields[7],
                        text=bytes.fromhex(fields[8]).decode("utf-8") if fields[8] != "-" else "",
                        author_path_requests=int(fields[9]), retry_filter_forgets=int(fields[10]),
                        session_author_known=fields[11] == "1", session_author_sig_pub=fields[12])
        compatible = observed["queued"] == valid and observed["awaiting_application_commit"] == valid
        if valid:
            compatible &= (observed["transport_consumed"] and observed["encrypted"] and not observed["source_unverified"]
                           and observed["out_hash"] == observed["queued_hash"] == case["expected_hash"]
                           and observed["conversation_destination"] == case["conversation_destination"]
                           and observed["text"] == case["expected_text"] and observed["author_path_requests"] == 0)
            if "_link_" in case["name"]:
                compatible &= observed["session_author_known"] and observed["session_author_sig_pub"] == case["author_public"][64:]
        else:
            compatible &= not observed["text"] and not observed["session_author_known"] and observed["session_author_sig_pub"] == "00" * 32
    else:
        assert len(fields) == 14 and fields[0] == "ANNOUNCE", fields
        names = ("parsed", "handled", "accepted", "learned", "registry_count", "path_present", "persisted", "reopened", "recalled", "blob_bytes")
        observed = {name: int(value) for name, value in zip(names, fields[1:11])}
        observed.update(destination_hex=fields[11], recalled_public64_hex=fields[12],
                        reason=bytes.fromhex(fields[13]).decode("utf-8") if fields[13] != "-" else "")
        compatible = observed["parsed"] == 1 and observed["destination_hex"] == case["expected_destination"]
        if valid:
            compatible &= (all(observed[name] == 1 for name in names[:-1]) and observed["blob_bytes"] > 0
                           and observed["recalled_public64_hex"] == case["expected_public"] and observed["reason"] == "accepted")
        else:
            compatible &= (all(observed[name] == 0 for name in ("handled", "accepted", "learned", "registry_count", "path_present", "persisted", "recalled", "blob_bytes"))
                           and observed["recalled_public64_hex"] == "-" and observed["reason"] == "signature_failed")
    return {**case, "native_fields": fields, "observed": observed, "compatible": bool(compatible)}


def main():
    run = configure()
    import LXMF
    import RNS
    RNS.loglevel = RNS.LOG_ERROR
    output, args = run.output, run.args
    assert not list(output.parent.glob(output.stem + ".*")), "Use a new result path; retain previous evidence"
    provenance = build_provenance(run)
    extra_paths = (Path(__file__), Path(__file__).with_name("reference_ed25519_policy.py"),
                   run.root / "tests/rns_lxmf_interop/ed25519_policy/point_encodings.json",
                   run.root / "tests/rns_lxmf_interop/ed25519_arithmetic/rfc8032.json")
    extra_before = {path.relative_to(run.root).as_posix(): sha(path) for path in extra_paths}
    oracle = {name: importlib.metadata.version(name) for name in ("rns", "lxmf", "cryptography")}
    with tempfile.TemporaryDirectory(prefix="trailmate-esp-strict-", dir=output.parent) as temporary:
        producer_output = Path(temporary) / "official.json"
        producer_command = [sys.executable, "-B", str(Path(__file__).with_name("reference_ed25519_policy.py")),
                            "--corpus-only", "--source-revision", args.source_revision, "--output", str(producer_output)]
        producer = subprocess.run(producer_command, capture_output=True)
        output.with_suffix(".producer-stdout.log").write_bytes(producer.stdout)
        output.with_suffix(".producer-stderr.log").write_bytes(producer.stderr)
        assert producer.returncode == 0, "Official corpus producer failed; inspect producer logs"
        fresh = producer_output.with_suffix(".esp-corpus.json")
        corpus_path = output.with_suffix(".esp-corpus.json")
        assert not corpus_path.exists(), "Do not replace an existing corpus"
        corpus_path.write_bytes(fresh.read_bytes())
    corpus_hash = sha(corpus_path)
    corpus = json.loads(corpus_path.read_text(encoding="utf-8"))
    assert corpus["source_revision"] == args.source_revision and corpus["oracle"] == oracle
    cases = official_expectations(corpus, RNS, LXMF)
    payload = "".join(case["command"] + "\n" for case in cases).encode("ascii")
    native_command = run.command
    if args.wsl_distribution:
        wrapper = ("import json,subprocess,sys; p=subprocess.run(sys.argv[1:],input=sys.stdin.buffer.read(),capture_output=True); "
                   "print(json.dumps(dict(exit=p.returncode,stdout_hex=p.stdout.hex(),stderr_hex=p.stderr.hex())))")
        native_command = ["wsl", "-d", args.wsl_distribution, "--exec", "python3", "-c", wrapper, *run.command[4:]]
    native = subprocess.run(native_command, input=payload, capture_output=True)
    if args.wsl_distribution:
        output.with_suffix(".launcher-stdout.log").write_bytes(native.stdout)
        output.with_suffix(".launcher-stderr.log").write_bytes(native.stderr)
        assert native.returncode == 0, "WSL launcher failed; inspect launcher logs"
        result = json.loads(native.stdout)
        native_exit, stdout, stderr = result["exit"], bytes.fromhex(result["stdout_hex"]), bytes.fromhex(result["stderr_hex"])
    else:
        native_exit, stdout, stderr = native.returncode, native.stdout, native.stderr
    output.with_suffix(".native.log").write_bytes(stdout)
    output.with_suffix(".stderr.log").write_bytes(stderr)
    lines = stdout.decode("utf-8").splitlines()
    failure, observed = None, []
    try:
        assert native_exit == 0, "Native probe did not exit successfully"
        assert len(lines) == len(cases), "Native output count differs from the fourteen inputs"
        observed = [observe(case, line) for case, line in zip(cases, lines)]
    except (AssertionError, ValueError) as error:
        failure = str(error)
    files = {**provenance["build_files_sha256"], **provenance["object_sha256"], **provenance["dependency_sha256"]}
    sources_after = {name: sha(run.root / name) for name in run.before}
    producer_after = {name: sha(run.root / name) for name in extra_before}
    build_after = {path: sha(path) for path in files}
    binary_after, corpus_after = sha(run.binary), sha(corpus_path)
    report = dict(source_revision=args.source_revision, source_manifest=run.manifest,
        oracle=oracle, native_exit=native_exit, native_command=native_command, invocation=run.invocation,
        producer_command=producer_command, producer_exit=producer.returncode,
        producer_inputs_sha256=extra_before, producer_inputs_after_sha256=producer_after,
        provenance=provenance, build_inputs_after_sha256=build_after, failure=failure,
        native_stdout_sha256=hashlib.sha256(stdout).hexdigest(), native_stderr_sha256=hashlib.sha256(stderr).hexdigest(),
        total=14, compatible=sum(case["compatible"] for case in observed), cases=observed,
        source_after_sha256=sources_after, source_stable=run.before == sources_after,
        producer_inputs_stable=extra_before == producer_after, build_inputs_stable=files == build_after,
        binary_stable=binary_after == run.binary_hash, probe_sha256=run.binary_hash, probe_after_sha256=binary_after,
        corpus_sha256={str(corpus_path.resolve()): corpus_hash}, corpus_after_sha256=corpus_after,
        corpus_stable=corpus_after == corpus_hash,
        native_payload_sha256=hashlib.sha256(payload).hexdigest(), sanitizer_clean=not stderr.strip(),
        scope="Actual ESP verified-envelope entry and complete fresh AnnounceIngestor using the production C Ed25519 verifier. Twelve canonical/S+L known/link/GROUP full/tail controls and two no-key-injection announce controls. Memory blob I/O, time/carrier and OpenSSL X25519 host ports remain explicit collaborators. No crypto-only native suite, physical RF, sockets, flash durability or whole-requirement acceptance.")
    output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    passed = (failure is None and report["compatible"] == report["total"] and report["sanitizer_clean"]
              and all(report[key] for key in ("source_stable", "producer_inputs_stable", "build_inputs_stable", "binary_stable", "corpus_stable")))
    print(json.dumps({key: report[key] for key in ("native_exit", "compatible", "total", "failure", "source_stable", "binary_stable", "sanitizer_clean")}))
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
