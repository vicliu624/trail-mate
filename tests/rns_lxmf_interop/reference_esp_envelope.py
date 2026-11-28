"""Replay independent LXMF vectors through the complete actual ESP accept method."""
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess
import tempfile

import LXMF
import RNS
from esp_peer_interop.reference_support import configure

run = configure(corpora=('linux', 'boundary', 'key'))
args, root, output, binary = run.args, run.root, run.output, run.binary
manifest, before, binary_before = run.manifest, run.before, run.binary_hash
corpus_path = Path(args.linux_corpus)
corpus = json.loads(corpus_path.read_text(encoding='utf-8-sig'))
for filename in (args.boundary_corpus, args.key_corpus):
    extra_path = Path(filename)
    for item in json.loads(extra_path.read_text(encoding='utf-8-sig'))['cases']:
        corpus['cases'].append({'name': extra_path.stem + '_' + item['name'],
            'wire': item['wire'], 'expected_accept': item['upstream_accepts'],
            'expected_hash': item['upstream_hash'], 'signature_expected': item['upstream_accepts']})
author = RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64)))
source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
RNS.loglevel = RNS.LOG_ERROR
cases = []
with tempfile.TemporaryFile() as errors:
    process = subprocess.Popen(run.command,
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=errors, text=True, encoding='utf-8')
    try:
        for original in corpus['cases']:
            if original['name'].endswith('bad_ciphertext'):
                continue  # Plaintext entry: ciphertext authentication is not under test here.
            wire = bytes.fromhex(original['wire'])
            reference_error = None
            try:
                reference = LXMF.LXMessage.unpack_from_bytes(wire)
                reference_valid = reference.signature_validated
                reference_hash = reference.hash.hex()
            except Exception as error:
                reference = None
                reference_valid = False
                reference_hash = None
                reference_error = type(error).__name__
            assert reference_hash == original['expected_hash']
            assert reference_valid == original.get('signature_expected', not original['name'].endswith('bad_signature'))
            assert wire[16:32] == source.hash
            modes = ['known', 'link', 'group']
            if original['expected_accept']:
                modes += ['unknown']
            for mode in modes:
                for tail in (False, True):
                    plaintext = wire[16:] if tail else wire
                    process.stdin.write(' '.join((mode, author.get_public_key().hex(), source.hash.hex(), wire[:16].hex(), plaintext.hex())) + '\n')
                    process.stdin.flush()
                    values = process.stdout.readline().split()
                    assert len(values) == 13, values
                    observed = {
                        'transport_consumed': values[0] == '1', 'awaiting_application_commit': values[1] == '1',
                        'queued': values[2] == '1', 'source_unverified': values[3] == '1', 'encrypted': values[4] == '1',
                        'out_hash': values[5], 'queued_hash': values[6], 'conversation_destination': values[7],
                        'text': bytes.fromhex(values[8]).decode('utf-8') if values[8] != '-' else '',
                        'author_path_requests': int(values[9]), 'retry_filter_forgets': int(values[10]),
                        'session_author_known': values[11] == '1', 'session_author_sig_pub': values[12],
                    }
                    expected = original['expected_accept']
                    compatible = observed['queued'] == expected
                    if expected:
                        compatible &= (observed['transport_consumed'] and observed['awaiting_application_commit']
                            and observed['out_hash'] == reference.hash.hex() and observed['queued_hash'] == reference.hash.hex()
                            and observed['text'] == reference.content.decode('utf-8') and observed['encrypted']
                            and observed['source_unverified'] == (mode == 'unknown')
                            and observed['author_path_requests'] == (1 if mode == 'unknown' else 0)
                            and observed['conversation_destination'] == (wire[:16] if mode == 'group' else source.hash).hex())
                        if mode == 'link':
                            compatible &= observed['session_author_known'] and observed['session_author_sig_pub'] == author.get_public_key()[32:].hex()
                    else:
                        compatible &= not observed['awaiting_application_commit'] and not observed['text']
                    cases.append({'name': original['name'] + '_' + mode + ('_tail' if tail else '_full'),
                        'upstream_signature_valid': reference_valid, 'upstream_error': reference_error, 'expected_queue': expected,
                        'wire': wire.hex(), 'observed': observed, 'compatible': bool(compatible)})
    finally:
        process.stdin.close()
        process.stdout.read()
        native_exit = process.wait()
        errors.seek(0)
        diagnostics = errors.read().decode('utf-8', errors='replace')
        output.with_suffix('.stderr.log').write_text(diagnostics, encoding='utf-8')
after = {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in before}
report = {
    'source_revision': args.source_revision,
    'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
    'native_exit': native_exit, 'compatible': sum(case['compatible'] for case in cases), 'total': len(cases),
    'source_stable': before == after, 'binary_stable': binary_before == hashlib.sha256(binary.read_bytes()).hexdigest(),
    'probe_sha256': binary_before, 'source_manifest': manifest,
    'invocation': run.invocation, 'native_command': run.command,
    'corpus_sha256': run.corpus_hashes,
    'corpus_stable': all(hashlib.sha256(Path(name).read_bytes()).hexdigest() == value for name, value in run.corpus_hashes.items()),
    'sanitizer_clean': not any(s in diagnostics for s in ('AddressSanitizer', 'LeakSanitizer', 'runtime error:')),
    'scope': 'Complete actual ESP acceptVerifiedEnvelopeForDestination, actual ESP C Ed25519 verifier, shared signed-domain/parser/materialisation and fixed incoming queues. Known/unknown author and late arrival are lookup collaborators; full/tail/direct-link/group entry contexts are exercised. No outer socket/RF/decryption, complete peer-directory recall, durable business-store or stamp-cost enforcement claim.',
    'cases': cases,
}
output.write_text(json.dumps(report, indent=2), encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit', 'compatible', 'total', 'source_stable', 'binary_stable', 'sanitizer_clean')}))
failures = [case['name'] for case in cases if not case['compatible']]
print('Failures:', json.dumps(failures[:30]))
raise SystemExit(0 if cases and native_exit == 0 and report['source_stable'] and report['binary_stable'] and report['corpus_stable'] and report['sanitizer_clean'] and not failures else 1)
