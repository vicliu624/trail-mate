"""Independent integer / cryptography (OpenSSL) oracle for the legacy C engine."""
import argparse
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path
import random
import shlex
import subprocess
import sys

import cryptography
from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.backends.openssl.backend import backend
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat

sys.path.insert(0, str(Path(__file__).with_name('ed25519_arithmetic')))
from bounds import audit

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--output', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--generation-manifest')
parser.add_argument('--wsl-distribution')
parser.add_argument('--baseline-probe')
parser.add_argument('--baseline-local-file')
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
for line in (root / 'tests/rns_lxmf_interop/requirements-reference.txt').read_text().splitlines():
    if line.startswith('cryptography=='):
        assert importlib.metadata.version('cryptography') == line.split('==')[1], line
directory = Path(__file__).with_name('ed25519_arithmetic')
binary = Path(args.probe_local_file)
manifest_path = Path(args.generation_manifest) if args.generation_manifest else binary.parent / 'generation_manifest.json'
manifest = json.loads(manifest_path.read_text(encoding='utf-8-sig'))
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()
before = {name: sha(root / name) for name in manifest['source_sha256']}
assert before == manifest['source_sha256'], 'Source changed since configuration'
binary_hash = sha(binary)
bounds = audit(root)
P = 2**255 - 19
L = 2**252 + 27742317777372353535851937790883648493
rng = random.Random(0xED25519)
random_bytes = lambda size: rng.randbytes(size)
encode = lambda b: b.hex() if b else '-'
integer = lambda b: int.from_bytes(b, 'little')
scalar = lambda n, size=32: n.to_bytes(size, 'little')
cases = []


def add(name, command, expected=None, category='arithmetic', **extra):
    cases.append(dict(name=name, command=command, expected=expected, category=category, **extra))


vectors = json.loads((directory / 'rfc8032.json').read_text())['vectors']
assert [len(bytes.fromhex(v['message'])) for v in vectors] == [0, 1, 2, 1023, 64]
signatures = []
for i, vector in enumerate(vectors):
    signatures.append((f'rfc8032_{vector["name"]}', bytes.fromhex(vector['seed']), bytes.fromhex(vector['message']), vector))
for i in range(128):
    signatures.append((f'random_{i}', random_bytes(32), random_bytes([0, 1, 31, 32, 63, 64, 127, 128, 255, 1024, 4096][i % 11]), None))
for name, seed, message, vector in signatures:
    key = Ed25519PrivateKey.from_private_bytes(seed)
    public = key.public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)
    signature = key.sign(message)
    if vector:
        assert public.hex() == vector['public_key'] and signature.hex() == vector['signature']
    add(name + '_sign', f'sign {seed.hex()} {encode(message)}', public.hex() + ' ' + signature.hex(), 'sign')
    add(name + '_verify', f'verify {public.hex()} {signature.hex()} {encode(message)}', '1', 'verify')
    variants = [('signature_bit', signature[:17] + bytes([signature[17] ^ 1]) + signature[18:], message, public),
                ('message_bit', signature, message + b'\x00', public),
                ('wrong_key', signature, message, Ed25519PrivateKey.from_private_bytes(random_bytes(32)).public_key().public_bytes(Encoding.Raw, PublicFormat.Raw))]
    for label, sig, msg, pub in variants:
        try:
            Ed25519PublicKey.from_public_bytes(pub).verify(sig, msg)
            raise AssertionError('Invalid control accepted')
        except InvalidSignature:
            pass
        add(name + '_' + label, f'verify {pub.hex()} {sig.hex()} {encode(msg)}', '0', 'invalid')
    # RFC 8032 section 5.1.7 requires S < L. The legacy verifier checks only
    # the high three bits. Record malleability without changing that policy.
    sig = signature[:32] + scalar(integer(signature[32:]) + L)
    try:
        key.public_key().verify(sig, message)
        raise AssertionError('OpenSSL accepted S >= L')
    except InvalidSignature:
        pass
    add(name + '_S_plus_L', f'verify {public.hex()} {sig.hex()} {encode(message)}', category='policy', openssl_accepts=False, rfc8032='reject: S >= L')

# Preserve behavior for public-key / R encodings and low-order points. These
# cases are policy observations; a result matching OpenSSL is not assumed.
points = [bytes(32), b'\x01' + bytes(31), scalar(P), scalar(P + 1), scalar(P - 1), b'\xff'*32]
for i, point in enumerate(points):
    for j, r in enumerate(points):
        for s in (0, L - 1, L, 2**253 - 1, 2**253):
            sig, msg = r + scalar(s), b'policy'
            try:
                Ed25519PublicKey.from_public_bytes(point).verify(sig, msg)
                accepted = True
            except (ValueError, InvalidSignature):
                accepted = False
            add(f'encoding_{i}_{j}_{s}', f'verify {point.hex()} {sig.hex()} {msg.hex()}', category='policy', openssl_accepts=accepted,
                rfc8032=('reject: S >= L' if s >= L else 'reject: noncanonical y coordinate' if i in (2,3,5) or j in (2,3,5)
                         else 'canonical low-order point: cofactored or stronger equation permitted'))
for i in range(256):
    add(f'random_malformed_{i}', f'verify {random_bytes(32).hex()} {random_bytes(64).hex()} {encode(random_bytes(i % 67))}', '0', 'invalid')

scalar_inputs = [0, 1, L - 1, L, L + 1, 2**252 - 1, 2**255, 2**256 - 1, 2**512 - 1]
scalar_inputs += [1 << bit for bit in range(512)] + [integer(random_bytes(64)) for _ in range(256)]
for i, value in enumerate(scalar_inputs):
    add(f'reduce_{i}', f'reduce {scalar(value,64).hex()}', scalar(value % L).hex())
triples = [(v, v, v) for v in (0, 1, L - 1, L, 2**255, 2**256 - 1)]
triples += [(integer(random_bytes(32)), integer(random_bytes(32)), integer(random_bytes(32))) for _ in range(512)]
for i, (a, b, c) in enumerate(triples):
    add(f'muladd_{i}', f'muladd {scalar(a).hex()} {scalar(b).hex()} {scalar(c).hex()}', scalar((a*b+c) % L).hex())

offsets = [0, 26, 51, 77, 102, 128, 153, 179, 204, 230]
value_of = lambda limbs: sum(v << offset for v, offset in zip(limbs, offsets))
for mode in range(5):
    n, d = (33,20) if mode in (1,2,3) else (11,10)
    limits = [n * (1 << (26 - i % 2)) // d for i in range(10)]
    fields = [[0]*10, [1]+[0]*9, limits, [-v for v in limits], [v if i%2 else -v for i,v in enumerate(limits)]]
    for i in range(10):
        for sign in (-1,1):
            row = [0]*10
            row[i] = limits[i]*sign
            fields.append(row)
    fields += [[rng.randint(-v, v) for v in limits] for _ in range(256)]
    for i, x in enumerate(fields):
        y = fields[(i*17 + 3) % len(fields)]
        a, b = value_of(x), value_of(y)
        expected = [a, a*b, a*a, 2*a*a, a*121666][mode] % P
        add(f'field_{mode}_{i}', f'field {mode} ' + ' '.join(map(str, x+y)), scalar(expected).hex())

for i in range(64):
    x, y = random_bytes(32), random_bytes(32)
    # MeshCore converts Edwards y to Montgomery u=(1+y)/(1-y), then
    # applies the RFC7748 ladder using the SHA512-expanded Ed25519 secret.
    ypub = Ed25519PrivateKey.from_private_bytes(y).public_key().public_bytes(Encoding.Raw, PublicFormat.Raw)
    ed_y = integer(ypub) & (2**255 - 1)
    u = ((1+ed_y) * pow(1-ed_y, -1, P)) % P
    secret = X25519PrivateKey.from_private_bytes(hashlib.sha512(x).digest()[:32]).exchange(X25519PublicKey.from_public_bytes(scalar(u)))
    add(f'exchange_{i}', f'exchange {x.hex()} {y.hex()}', secret.hex(), 'exchange')

payload = '\n'.join(c['command'] for c in cases) + '\n'
env = dict(os.environ, WSL_UTF8='1', ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')


def invoke(probe):
    native = ['env', 'ASAN_OPTIONS='+env['ASAN_OPTIONS'], 'UBSAN_OPTIONS='+env['UBSAN_OPTIONS'], probe]
    command = [probe]
    if args.wsl_distribution:
        # Keep WSL launcher diagnostics separate from the native probe stderr.
        # JSON transports the exact native exit status/stdout/stderr through WSL.
        wrapper = ('import json,subprocess,sys; '
                   'p=subprocess.run(sys.argv[1:],input=sys.stdin.buffer.read(),capture_output=True); '
                   'print(json.dumps(dict(returncode=p.returncode,stdout=p.stdout.decode("ascii"),stderr=p.stderr.decode("utf-8",errors="replace"))))')
        command = ['wsl', '-d', args.wsl_distribution, '--exec', 'python3', '-c', wrapper, *native]
    transport = subprocess.run(command, input=payload, text=True, encoding='utf-8', errors='replace', capture_output=True, env=env)
    if args.wsl_distribution:
        assert transport.returncode == 0, (command, transport.stderr)
        result = json.loads(transport.stdout)
        result['launcher_stderr'] = transport.stderr
    else:
        result = dict(returncode=transport.returncode, stdout=transport.stdout, stderr=transport.stderr, launcher_stderr='')
    result['command'] = command
    result['native_command'] = native
    return result


run = invoke(args.probe)
output = Path(args.output)
output.parent.mkdir(parents=True, exist_ok=True)
output.with_suffix('.stderr.log').write_text(run['stderr'], encoding='utf-8')
output.with_suffix('.launcher-stderr.log').write_text(run['launcher_stderr'], encoding='utf-8')
assert run['returncode'] == 0, run
assert not run['stderr'].strip(), run
actual = run['stdout'].splitlines()
assert len(actual) == len(cases), (len(actual),len(cases))
for case, result in zip(cases, actual):
    case['actual'] = result
    if case['expected'] is not None:
        assert result == case['expected'], case
baseline_hash = None
if args.baseline_probe:
    assert args.baseline_local_file
    baseline_hash = sha(args.baseline_local_file)
    baseline = invoke(args.baseline_probe)
    assert baseline['returncode'] == 0 and not baseline['stderr'].strip(), baseline
    assert baseline['stdout'].splitlines() == actual, 'Behavior differs from the pre-fix baseline'
    assert sha(args.baseline_local_file) == baseline_hash
after = {name: sha(root / name) for name in before}
assert before == after and sha(binary) == binary_hash, 'Inputs changed during replay'
compile_commands = binary.parent / 'compile_commands.json'
if not compile_commands.is_file():
    # add_subdirectory targets share the root CMake compilation catalog.
    compile_commands = binary.parent.parent / 'compile_commands.json'
commands = json.loads(compile_commands.read_text(encoding='utf-8-sig'))
selected = [c for c in commands if 'ed25519_arithmetic_probe.dir' in c.get('command', '') or 'ed25519_arithmetic_probe.dir' in str(c.get('arguments', []))]
assert len(selected) == 9, f'Expected eight C and one C++ compile commands, got {len(selected)}'
for entry in selected:
    flags = entry.get('command', ' '.join(entry.get('arguments', [])))
    assert '-fsanitize=address,undefined' in flags and '-fno-sanitize-recover=all' in flags
    assert '-fno-sanitize=' not in flags, flags


def local_path(name):
    if os.name == 'nt' and name.startswith('/mnt/') and name[6] == '/':
        return Path(name[5].upper() + ':' + name[6:])
    return Path(name)


objects = {}
headers = [root / name for name in before if '/crypto/ed25519/' in name and name.endswith('.h')]
for entry in selected:
    tokens = entry.get('arguments') or shlex.split(entry['command'])
    obj = local_path(entry['directory']) / tokens[tokens.index('-o')+1]
    source = local_path(entry['file'])
    assert obj.stat().st_mtime_ns >= max(p.stat().st_mtime_ns for p in [source,*headers]), f'Stale object: {obj}'
    assert binary.stat().st_mtime_ns >= obj.stat().st_mtime_ns, f'Stale link: {binary}'
    objects[str(obj)] = sha(obj)
report = dict(source_revision=args.source_revision, source_sha256=before, source_stable=True,
              probe_sha256=binary_hash, baseline_probe_sha256=baseline_hash,
              invocation=[sys.executable,*sys.argv], native_command=run['native_command'], transport_command=run['command'],
              corpus_sha256=hashlib.sha256(payload.encode()).hexdigest(),
              compile_commands=selected, compile_commands_sha256=sha(compile_commands),
              object_sha256=objects,
              cryptography=cryptography.__version__, openssl=backend.openssl_version_text(),
              integer_bounds=bounds, cases=cases, passed=len(cases), failed=0,
              boundary='Local vendor arithmetic/API evidence. Worker, Token/GROUP and target acceptance are separate integrated evidence.')
output.write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
print(json.dumps({'passed':len(cases),'failed':0,'output':str(output),'probe_sha256':binary_hash}))
