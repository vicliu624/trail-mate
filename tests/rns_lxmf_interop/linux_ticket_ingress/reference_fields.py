"""Bounded raw ticket extraction only; native signature/storage/sender are separate."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

from RNS.vendor import umsgpack

parser = argparse.ArgumentParser()
parser.add_argument("--probe", type=Path, required=True)
parser.add_argument("--output", type=Path, required=True)
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
manifest_path = args.probe.parent / "generation_manifest.json"
manifest = json.loads(manifest_path.read_text())
sources = dict(manifest["source_sha256"])
dependency_file = args.probe.parent / "CMakeFiles/f02_ticket_fields.dir/probe_fields.cpp.o.d"
dependency_text = dependency_file.read_text().replace("\\\n", " ")
external = {}
for name in shlex.split(dependency_text.split(": ", 1)[1]):
    path = Path(name).resolve()
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    if path.is_relative_to(root):
        sources[path.relative_to(root).as_posix()] = digest
    else:
        external[str(path)] = digest
commands_path = args.probe.parent / "compile_commands.json"
commands = json.loads(commands_path.read_text())
assert len(commands) == 1 and "-fsanitize=address,undefined" in commands[0]["command"]
commands_hash = hashlib.sha256(commands_path.read_bytes()).hexdigest()
assert sources == {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in sources}
binary = hashlib.sha256(args.probe.read_bytes()).hexdigest()
pack = umsgpack.packb
ticket = bytes(range(16))
valid = [1000.25, ticket]
cases = []


def add(name, raw, status, expires=0, expected=bytes(16)):
    cases.append((name, raw, status, expires, expected))


def payload(field):
    return pack([1.0, b"", b"content", {12: field}])


add("normal", payload(valid), 2, 1000.25, ticket)
add("zero_ticket", payload([1000, bytes(16)]), 2, 1000, bytes(16))
add("negative_expiry_is_only_parsed_not_admitted", payload([-1, ticket]), 2, -1, ticket)
add("zero_expiry_is_only_parsed_not_admitted", payload([0, ticket]), 2, 0, ticket)
add("extra_ticket_items", payload(valid + [None, [1, 2], {"k": True}]), 2, 1000.25, ticket)
add("float_key", pack([1, b"", b"", {12.0: valid}]), 2, 1000.25, ticket)
add("unknown_fields", pack([1, b"", b"", {"12": None, 99: [1, 2], 12: valid, -1: b"other"}]), 2, 1000.25, ticket)
add("fifth_and_extra", pack([1, b"", b"", {12: valid}, bytes(32), None]), 2, 1000.25, ticket)
for name, value in (("empty", []), ("short", [1000]), ("nil", None), ("map", {}),
                    ("string_ticket", [1000, "x" * 16]), ("short_ticket", [1000, bytes(15)]),
                    ("long_ticket", [1000, bytes(17)]), ("list_ticket", [1000, list(ticket)]),
                    ("nil_ticket", [1000, None]), ("bool_expiry", [True, ticket]),
                    ("string_expiry", ["1000", ticket]), ("nan", [float("nan"), ticket]),
                    ("positive_inf", [float("inf"), ticket]), ("negative_inf", [-float("inf"), ticket])):
    add(name, payload(value), 1)
for name, fields in (("missing", {}), ("unknown_only", {99: valid}), ("string_key", {"12": valid})):
    add(name, pack([1, b"", b"", fields]), 0)
raw = payload(valid)
for cut in range(len(raw)):
    add("truncated_" + str(cut), raw[:cut], 1)
add("trailing_bytes", raw + b"\x00", 1)
add("short_payload", pack([1, b"", b""]), 1)
add("fields_not_map", pack([1, b"", b"", []]), 1)
for tag, size_bytes in ((b"\xc4", b"\x10"), (b"\xc5", b"\x00\x10"), (b"\xc6", b"\x00\x00\x00\x10")):
    add("bytes_tag_" + tag.hex(), b"\x94\x01\xc4\x00\xc4\x00\x81\x0c\x92" + pack(1000.25) + tag + size_bytes + ticket, 2, 1000.25, ticket)
duplicate = b"\x94\x01\xc4\x00\xc4\x00\x82\x0c" + pack(valid) + b"\x0c" + pack(valid)
try:
    umsgpack.unpackb(duplicate)
    raise AssertionError("Pinned official decoder unexpectedly permits duplicate keys")
except umsgpack.DuplicateKeyException:
    pass
add("duplicate_ticket", duplicate, 1)
deep = None
for _ in range(40):
    deep = [deep]
add("bounded_depth", payload(valid + [deep]), 1)

with tempfile.TemporaryFile() as errors:
    process = subprocess.Popen([str(args.probe.resolve())], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
        stderr=errors, text=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1",
        UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1"))
    for name, data, status, expires, expected in cases:
        process.stdin.write(f"{data.hex() or '-'} {status} {expires} {expected.hex()}\n")
        process.stdin.flush()
        assert process.stdout.readline().strip() == "OK", name
    process.stdin.close()
    summary = process.stdout.read().strip()
    code = process.wait()
    errors.seek(0)
    diagnostics = errors.read().decode(errors="replace")
assert code == 0 and not diagnostics, diagnostics
assert summary == f"DONE {len(cases)} 3", summary
assert binary == hashlib.sha256(args.probe.read_bytes()).hexdigest()
assert sources == {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in sources}
assert external == {name: hashlib.sha256(Path(name).read_bytes()).hexdigest() for name in external}
assert commands_hash == hashlib.sha256(commands_path.read_bytes()).hexdigest()
result = {"scope": __doc__, "source_revision": manifest["source_revision"], "source_sha256": sources,
    "external_header_sha256": external, "compile_commands_sha256": commands_hash, "compile_commands": commands,
    "compiler_dependency_sha256": hashlib.sha256(dependency_file.read_bytes()).hexdigest(),
    "binary_sha256": binary, "cases": [value[0] for value in cases], "span_guards": 3,
    "native_exit": code, "stderr": diagnostics, "ticket_bytes_logged": False,
    "limits": "Extraction does not authenticate, apply trusted UTC, persist or send. Actual ingress/provider/sender remains separate."}
args.output.write_text(json.dumps(result, indent=2) + "\n")
print(json.dumps({"field_cases": len(cases), "span_guards": 3, "native_exit": code}))
