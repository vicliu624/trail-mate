"""Replay the independent parser boundary corpus at actual Linux text materialisation."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

import LXMF
import RNS
from RNS.vendor import umsgpack as mp

parser = argparse.ArgumentParser()
parser.add_argument('--probe', required=True)
parser.add_argument('--probe-local-file', required=True)
parser.add_argument('--corpus', required=True, action='append')
parser.add_argument('--output', required=True)
parser.add_argument('--source-revision', required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
RNS.loglevel = RNS.LOG_ERROR
corpora = [json.loads(Path(path).read_text(encoding='utf-8-sig')) for path in args.corpus]
corpus = {'oracle': corpora[0]['oracle'], 'cases': [case for item in corpora for case in item['cases']]}
author = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
           'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', *command]
cases = []
with tempfile.TemporaryFile() as errors:
    process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=errors, text=True, encoding='utf-8', errors='replace')
    try:
        ready = process.stdout.readline().split()
        assert len(ready) == 3 and ready[0] == 'READY', ready
        recipient = RNS.Identity(create_keys=False)
        assert recipient.load_public_key(bytes.fromhex(ready[1]))
        destination = bytes.fromhex(ready[2])
        RNS.Identity.remember(bytes(32), destination, recipient.get_public_key())
        for original in corpus['cases']:
            payload = bytes.fromhex(original['wire'])[96:]
            try:
                decoded = mp.unpackb(payload)
                raw_four = payload if len(decoded) == 4 else mp.packb(decoded[:4])
            except (mp.DuplicateKeyException, mp.UnhashableKeyException, mp.InvalidStringException):
                # Malformed controls have no legal canonical domain. Retain the
                # original reviewer's signed-four domain to prove structural
                # rejection rather than relying on a mismatched signature.
                raw_four = b'\x94' + payload[1:-1] if payload[:1] == b'\x95' and payload[-1:] == b'\xc0' else payload
            prefix = destination + source.hash
            digest = RNS.Identity.full_hash(prefix + raw_four)
            wire = prefix + author.sign(prefix + raw_four + digest) + payload
            reference_error = None
            try:
                reference = LXMF.LXMessage.unpack_from_bytes(wire)
                reference_accepts = reference.signature_validated
                reference_hash = reference.hash.hex()
            except Exception as error:
                reference_accepts = False
                reference_hash = None
                reference_error = type(error).__name__
            assert reference_accepts == original['upstream_accepts'], original['name']
            blob = destination + recipient.encrypt(wire[16:])
            process.stdin.write('IN ' + author.get_public_key().hex() + ' ' + blob.hex() + '\n')
            process.stdin.flush()
            result = process.stdout.readline().split()
            assert len(result) == 6 and result[0] == 'IN', result
            observed = {'accepted': result[1] == '1', 'hash': result[2],
                        'text': bytes.fromhex(result[3]).decode('utf-8'),
                        'encrypted': result[4] == '1', 'source_unverified': result[5] == '1'}
            compatible = observed['accepted'] == reference_accepts
            if reference_accepts:
                compatible &= (observed['hash'] == reference_hash and observed['text'] == 'Body'
                               and observed['encrypted'] and not observed['source_unverified'])
            else:
                compatible &= observed['hash'] == 'a5' * 32 and observed['text'] == 'unchanged'
            cases.append({'name': original['name'], 'upstream_accepts': reference_accepts,
                          'upstream_error': reference_error, 'wire': wire.hex(), 'blob': blob.hex(),
                          'observed': observed, 'compatible': bool(compatible)})
    finally:
        process.stdin.close()
        process.stdout.read()
        native_exit = process.wait()
        errors.seek(0)
        diagnostics = errors.read().decode('utf-8', errors='replace')
        Path(args.output).with_suffix('.stderr.log').write_text(diagnostics, encoding='utf-8')
assert native_exit == 0, diagnostics
report = {'source_revision': args.source_revision, 'oracle': corpus['oracle'], 'probe_exit': native_exit,
          'probe_sha256': hashlib.sha256(Path(args.probe_local_file).read_bytes()).hexdigest(),
          'compatible': sum(case['compatible'] for case in cases), 'total': len(cases), 'cases': cases,
          'sanitizer_clean': not any(marker in diagnostics for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer')),
          'scope': 'Actual Linux decodePropagatedText/materialiseVerifiedText with real crypto and SQLite identity. Author recall collaborator; no full carrier ingress, durable business commit or device claim.'}
Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('probe_exit', 'compatible', 'total', 'probe_sha256', 'sanitizer_clean')}))
for case in cases:
    if not case['compatible']:
        print(case['name'], 'upstream=' + str(case['upstream_accepts']), 'native=' + str(case['observed']['accepted']))
raise SystemExit(0 if report['sanitizer_clean'] and all(case['compatible'] for case in cases) else 1)
