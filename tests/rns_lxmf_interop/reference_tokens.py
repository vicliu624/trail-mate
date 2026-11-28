"""Independently compare actual production Token helpers with official RNS."""
import argparse
import hashlib
import hmac
import importlib.metadata
import json
from pathlib import Path
import subprocess
import tempfile

from RNS.Cryptography import Token
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--probe', required=True)
    parser.add_argument('--wsl-distribution')
    parser.add_argument('--backend', required=True)
    parser.add_argument('--source-revision', required=True)
    parser.add_argument('--source-hash', required=True)
    parser.add_argument('--output', required=True)
    args = parser.parse_args()
    command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
               'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
    if args.wsl_distribution:
        command = ['wsl', '-d', args.wsl_distribution, '--exec'] + command
    cases = []
    with tempfile.TemporaryFile() as errors:
        process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                   stderr=errors, text=True, encoding='utf-8')
        def request(operation, key, iv, payload, capacity):
            line = ' '.join([operation, key.hex() or '-', iv.hex() or '-', payload.hex() or '-', str(capacity)])
            process.stdin.write(line + '\n')
            process.stdin.flush()
            response = process.stdout.readline()
            if not response:
                raise RuntimeError('Production probe stopped')
            result = json.loads(response)
            assert result['guard_intact'], result
            return result

        def record(name, result, accepted, plaintext=None, reference=None, length=None):
            match = result['accepted'] == accepted
            if accepted and plaintext is not None:
                match &= bytes.fromhex(result['output']) == plaintext
            if accepted and reference is not None:
                match &= reference.decrypt(bytes.fromhex(result['output'])) == plaintext
            if not accepted:
                match &= result['untouched']
            if length is not None:
                match &= result['length'] == length
            cases.append({'name': name, 'expected_accept': accepted, 'compatible': bool(match),
                          'output_length': result['length'], 'guard_intact': result['guard_intact'],
                          'output_untouched_on_rejection': result['untouched'] if not accepted else None})

        try:
            for key_size in (32, 64):
                key = bytes(range(key_size))  # Public fixed test material only.
                reference = Token(key)
                iv = bytes(range(16))
                for length in (0, 1, 15, 16, 17, 31, 32, 255, 256, 511, 4096, 12000):
                    plaintext = bytes((i * 37 + 19) % 256 for i in range(length))
                    encrypted = reference.encrypt(plaintext)
                    result = request('D', key, b'', encrypted, length)
                    record(f'{key_size}:python_to_product:{length}', result, True, plaintext)
                    result = request('E', key, iv, plaintext, length + 64)
                    product = bytes.fromhex(result['output']) if result['accepted'] else b''
                    match = result['accepted'] and reference.decrypt(product) == plaintext and product[:16] == iv
                    cases.append({'name': f'{key_size}:product_to_python:{length}', 'compatible': bool(match),
                                  'expected_accept': True, 'output_length': result['length'],
                                  'guard_intact': result['guard_intact']})
                    required = length + (16 - length % 16) + 48
                    record(f'{key_size}:small_encrypt_buffer:{length}',
                           request('E', key, iv, plaintext, required - 1), False, length=required)
                    if length:
                        record(f'{key_size}:small_decrypt_buffer:{length}',
                               request('D', key, b'', encrypted, length - 1), False, length=length)
                    if key_size == 64:
                        record(f'64:legacy_decrypt:{length}', request('D64', key, b'', encrypted, length), True, plaintext)
                        legacy = request('E64', key, iv, plaintext, length + 64)
                        legacy_ok = legacy['accepted'] and reference.decrypt(bytes.fromhex(legacy['output'])) == plaintext
                        cases.append({'name': f'64:legacy_encrypt:{length}', 'expected_accept': True,
                                      'compatible': bool(legacy_ok), 'guard_intact': legacy['guard_intact']})
                valid = reference.encrypt(b'Authenticated payload')
                tampered = bytearray(valid)
                tampered[-1] ^= 1
                for name, token in [('tampered', bytes(tampered)), ('plaintext', b'Authenticated payload'),
                                    ('truncated', valid[:16]), ('empty', b''),
                                    ('non_block_ciphertext', valid[:-33] + valid[-32:])]:
                    rejected = False
                    try:
                        reference.decrypt(token)
                    except Exception:
                        rejected = True
                    assert rejected, name
                    record(f'{key_size}:{name}', request('D', key, b'', token, 256), False, length=256)
                wrong_key = bytes(x ^ 0x80 for x in key)
                record(f'{key_size}:wrong_key', request('D', wrong_key, b'', valid, 256), False, length=256)
                # Authenticated but invalid final PKCS7 length: independent CBC/HMAC construction.
                pad_invalid = b'x' * 15 + bytes([17])
                encryptor = Cipher(algorithms.AES(key[key_size // 2:]), modes.CBC(iv)).encryptor()
                body = iv + encryptor.update(pad_invalid) + encryptor.finalize()
                token = body + hmac.new(key[:key_size // 2], body, hashlib.sha256).digest()
                rejected = False
                try:
                    reference.decrypt(token)
                except Exception:
                    rejected = True
                assert rejected
                record(f'{key_size}:authenticated_invalid_padding', request('D', key, b'', token, 256), False, length=256)
            for key_size in (0, 16, 31, 33, 48, 63, 65):
                key = bytes(range(key_size))
                record(f'invalid_key:{key_size}:encrypt', request('E', key, bytes(16), b'data', 256), False, length=256)
                record(f'invalid_key:{key_size}:decrypt', request('D', key, b'', bytes(64), 256), False, length=256)
        finally:
            process.stdin.close()
            process.wait()
        errors.seek(0)
        stderr = errors.read().decode('utf-8', errors='replace')
    sanitizer_clean = not any(marker in stderr for marker in ('ERROR: AddressSanitizer', 'runtime error:', 'LeakSanitizer', 'AddressSanitizer:DEADLYSIGNAL'))
    report = {'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'cryptography')},
              'backend': args.backend, 'source_revision': args.source_revision, 'source_hash': args.source_hash,
              'scope': 'Production Token helpers; software AES with OpenSSL hashes is host coverage, not ESP hardware or GROUP config/ingress acceptance',
              'native_exit': process.returncode, 'stderr': stderr, 'sanitizer_clean': sanitizer_clean, 'cases': cases,
              'compatible': sum(c['compatible'] for c in cases), 'total': len(cases)}
    Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps({k: report[k] for k in ('oracle', 'backend', 'source_revision', 'source_hash', 'native_exit', 'compatible', 'total')}))
    raise SystemExit(0 if process.returncode == 0 and sanitizer_clean and all(c['compatible'] for c in cases) else 1)


if __name__ == '__main__':
    main()
