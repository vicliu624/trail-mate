"""Drive production Linux propagated decode/encode with official Python peers."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess
import tempfile

import RNS
import LXMF
from RNS.vendor import umsgpack


def run():
    parser = argparse.ArgumentParser()
    parser.add_argument('--probe', required=True)
    parser.add_argument('--wsl-distribution')
    parser.add_argument('--source-revision', required=True)
    parser.add_argument('--output', required=True)
    parser.add_argument('--require-compatible', action='store_true')
    parser.add_argument('--extended-canonical', action='store_true')
    parser.add_argument('--source-manifest')
    parser.add_argument('--probe-local-file')
    args = parser.parse_args()
    RNS.loglevel = RNS.LOG_ERROR
    command = ['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
               'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
    if args.wsl_distribution:
        command = ['wsl', '-d', args.wsl_distribution, '--exec'] + command
    cases = []
    with tempfile.TemporaryFile() as errors:
        process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                   stderr=errors, text=True, encoding='utf-8')
        try:
            ready = process.stdout.readline().split()
            if len(ready) != 3 or ready[0] != 'READY':
                raise RuntimeError('Probe did not initialize: ' + repr(ready))
            product_public = bytes.fromhex(ready[1])
            product_destination = bytes.fromhex(ready[2])
            public_recipient = RNS.Identity(create_keys=False)
            assert public_recipient.load_public_key(product_public)
            destination = RNS.Destination(public_recipient, RNS.Destination.OUT,
                                          RNS.Destination.SINGLE, 'lxmf', 'delivery')
            assert destination.hash == product_destination
            author = RNS.Identity(create_keys=False)
            assert author.load_private_key(bytes(range(64)))
            source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
            RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
            RNS.Identity.remember(bytes(32), product_destination, product_public)
            content = 'Official Python to production Linux 中文'

            def request(value):
                process.stdin.write(value + '\n')
                process.stdin.flush()
                line = process.stdout.readline().split()
                if not line:
                    raise RuntimeError('Probe stopped while processing input')
                return line

            def receive(name, wire, expected, original_hash, tamper_ciphertext=False):
                decoded = LXMF.LXMessage.unpack_from_bytes(wire)
                assert decoded.signature_validated == (not name.endswith('bad_signature'))
                blob = product_destination + public_recipient.encrypt(wire[16:])
                if tamper_ciphertext:
                    changed = bytearray(blob)
                    changed[-1] ^= 1
                    blob = bytes(changed)
                result = request('IN ' + author.get_public_key().hex() + ' ' + blob.hex())
                assert len(result) == 6 and result[0] == 'IN', result
                observed = {'accepted': result[1] == '1', 'hash': result[2],
                            'text': bytes.fromhex(result[3]).decode('utf-8'),
                            'encrypted': result[4] == '1', 'source_unverified': result[5] == '1'}
                compatible = observed['accepted'] == expected
                if expected:
                    compatible &= (observed['hash'] == original_hash.hex() and observed['text'] == content
                                   and observed['encrypted'] and not observed['source_unverified'])
                else:
                    compatible &= observed['text'] == 'unchanged' and observed['hash'] == 'a5' * 32
                cases.append({'name': name, 'expected_accept': expected, 'expected_hash': original_hash.hex(),
                              'wire': wire.hex(), 'encrypted_blob': blob.hex(),
                              'observed': observed, 'compatible': compatible})

            fields_cases = [
                ('empty', {}), ('optional_unknown', {0x7fff: b'future extension'}),
                ('telemetry', {LXMF.FIELD_TELEMETRY: umsgpack.packb({1: [1, 2, 3]})}),
                ('ticket', {LXMF.FIELD_TICKET: [1796256000.0, bytes(range(16))]}),
            ]
            for field_name, fields in fields_cases:
                message = LXMF.LXMessage(destination, source, content=content, title='Reference', fields=fields)
                message.timestamp = 1794441600.0
                message.defer_stamp = True
                message.pack()
                original = umsgpack.unpackb(message.packed[96:])
                assert len(original) == 4
                for stamp_name, payload in [
                    ('absent', original), ('nil', original + [None]),
                    ('binary', original + [bytes([0x55]) * 32]),
                ]:
                    receive(field_name + '_' + stamp_name,
                            message.packed[:96] + umsgpack.packb(payload), True, message.hash)
                bad = bytearray(message.packed)
                bad[32] ^= 1
                receive(field_name + '_bad_signature', bytes(bad), False, message.hash)
                receive(field_name + '_bad_ciphertext', message.packed, False, message.hash, True)

            if args.extended_canonical:
                import struct
                from reference_canonicalisation_matrix import optional_values, wide
                for field_name, optional in optional_values():
                    message = LXMF.LXMessage(destination, source, content=content, title='Typed reference', fields={0x7fff: optional})
                    message.timestamp = 1.5
                    message.defer_stamp = True
                    message.pack()
                    payload = umsgpack.unpackb(message.packed[96:])
                    receive('typed_' + field_name + '_canonical_four', message.packed, True, message.hash)
                    receive('typed_' + field_name + '_canonical_fifth',
                            message.packed[:96] + umsgpack.packb(payload + [None]), True, message.hash)
                    nonminimal = wide(payload + [None])
                    assert umsgpack.packb(umsgpack.unpackb(nonminimal)[:4]) == message.packed[96:]
                    receive('typed_' + field_name + '_nonminimal_fifth', message.packed[:96] + nonminimal, True, message.hash)
                    raw_four = wide(payload)
                    domain = message.packed[:32] + raw_four
                    raw_hash = RNS.Identity.full_hash(domain)
                    receive('typed_' + field_name + '_raw_four',
                            message.packed[:32] + author.sign(domain + raw_hash) + raw_four, True, raw_hash)
                    receive('typed_' + field_name + '_raw_four_bad_signature', message.packed[:96] + raw_four, False, raw_hash)

                # Known critical fields must retain their meaning with any legal
                # integer-key encoding. The ordinary-text decoder must not turn
                # an unsupported/malformed custom message into ordinary text.
                critical_fields = {LXMF.FIELD_CUSTOM_TYPE: b'reviewer.unsupported', LXMF.FIELD_CUSTOM_DATA: b'binary data'}
                message = LXMF.LXMessage(destination, source, content=content, title='Critical fields', fields=critical_fields)
                message.timestamp = 1.5
                message.defer_stamp = True
                message.pack()
                payload = umsgpack.unpackb(message.packed[96:])
                first_three = b''.join(umsgpack.packb(value) for value in payload[:3])
                def key(number, signed):
                    return b'\xd2' + struct.pack('>i', number) if signed else umsgpack.packb(number)
                def fields_wire(type_signed, data_signed, include_type=True, include_data=True):
                    pairs = []
                    if include_type:
                        pairs.append(key(LXMF.FIELD_CUSTOM_TYPE, type_signed) + umsgpack.packb(critical_fields[LXMF.FIELD_CUSTOM_TYPE]))
                    if include_data:
                        pairs.append(key(LXMF.FIELD_CUSTOM_DATA, data_signed) + umsgpack.packb(critical_fields[LXMF.FIELD_CUSTOM_DATA]))
                    return bytes([0x80 | len(pairs)]) + b''.join(pairs)
                def custom(name, packed_fields, fifth=False):
                    packed = (b'\x95' if fifth else b'\x94') + first_three + packed_fields + (b'\xc0' if fifth else b'')
                    if fifth:
                        wire = message.packed[:96] + packed
                    else:
                        domain = message.packed[:32] + packed
                        wire = message.packed[:32] + author.sign(domain + RNS.Identity.full_hash(domain)) + packed
                    reference = LXMF.LXMessage.unpack_from_bytes(wire)
                    assert reference.signature_validated
                    receive('critical_' + name, wire, False, reference.hash)
                custom('canonical_four', fields_wire(False, False))
                custom('canonical_fifth', fields_wire(False, False), True)
                custom('signed_integer_keys_four', fields_wire(True, True))
                custom('signed_integer_keys_fifth', fields_wire(True, True), True)
                custom('mixed_signed_type_key', fields_wire(True, False))
                custom('mixed_signed_data_key', fields_wire(False, True))
                custom('signed_type_without_data', fields_wire(True, False, include_data=False))
                custom('signed_data_without_type', fields_wire(False, True, include_type=False))

                # Upstream dictionaries compare integral float keys with int
                # keys by value. Reserved fields must keep that meaning.
                for tag, fmt in ((b'\xca', '>f'), (b'\xcb', '>d')):
                    for include_type, include_data in ((True, True), (True, False), (False, True)):
                        fields = []
                        if include_type:
                            fields.append(tag + struct.pack(fmt, LXMF.FIELD_CUSTOM_TYPE) + umsgpack.packb(b'reviewer.unsupported'))
                        if include_data:
                            fields.append(tag + struct.pack(fmt, LXMF.FIELD_CUSTOM_DATA) + umsgpack.packb(b'binary data'))
                        packed_fields = bytes([0x80 | len(fields)]) + b''.join(fields)
                        for fifth in (False, True):
                            packed = (b'\x95' if fifth else b'\x94') + first_three + packed_fields + (b'\xc0' if fifth else b'')
                            canonical = umsgpack.packb(umsgpack.unpackb(packed)[:4]) if fifth else packed
                            domain = message.packed[:32] + canonical
                            digest = RNS.Identity.full_hash(domain)
                            wire = message.packed[:32] + author.sign(domain + digest) + packed
                            reference = LXMF.LXMessage.unpack_from_bytes(wire)
                            assert reference.signature_validated
                            assert (LXMF.FIELD_CUSTOM_TYPE in reference.fields) == include_type
                            assert (LXMF.FIELD_CUSTOM_DATA in reference.fields) == include_data
                            receive(f'critical_float_{fmt[-1]}_{include_type}_{include_data}_{fifth}', wire, False, reference.hash)

            # Reverse direction: call the actual current product encoder.
            recipient = RNS.Identity(create_keys=False)
            assert recipient.load_private_key(bytes(range(64, 128)))
            recipient_destination = RNS.Destination(recipient, RNS.Destination.OUT,
                                                    RNS.Destination.SINGLE, 'lxmf', 'delivery')
            result = request('OUT ' + recipient.get_public_key().hex() + ' ' + recipient_destination.hash.hex())
            assert len(result) == 5 and result[:2] == ['OUT', '1'], result
            blob = bytes.fromhex(result[2])
            assert blob[:16] == recipient_destination.hash
            tail = recipient.decrypt(blob[16:])
            assert tail is not None
            RNS.Identity.remember(bytes(32), recipient_destination.hash, recipient.get_public_key())
            outgoing = LXMF.LXMessage.unpack_from_bytes(blob[:16] + tail)
            assert outgoing.signature_validated and outgoing.hash.hex() == result[3]
            assert RNS.Identity.full_hash(blob).hex() == result[4]
            test_ratchet = RNS.Identity._generate_ratchet()
            enforced_plaintext = recipient.decrypt(blob[16:], ratchets=[test_ratchet], enforce_ratchets=True)
            reverse = {'blob': blob.hex(), 'message_hash': result[3], 'signature_valid': outgoing.signature_validated,
                       'base_identity_decrypts': True, 'ratchet_enforced_decrypts': enforced_plaintext is not None,
                       'scope': 'Current encoder receives long-term public64 only. This observes current base-key ciphertext; no verified announce or sender ratchet-store input is injected.'}
        finally:
            process.stdin.close()
            process.wait()
            errors.seek(0)
            stderr = errors.read().decode('utf-8', errors='replace')
            Path(args.output).with_suffix('.stderr.log').write_text(stderr, encoding='utf-8')
        if process.returncode:
            raise RuntimeError(f'Native probe exit {process.returncode}; inspect stderr log')
    report = {'source_revision': args.source_revision,
              'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
              'scope': 'Actual Linux decodePropagatedText / encodePropagatedText, OpenSSL and SQLite identity with ASan/UBSan; no TCP/LoRa ingress gate, durable business commit, link establishment or hardware verification. Binary fifth field tests signing domain, not stamp cost validity.',
              'probe_command': command, 'probe_exit_code': process.returncode,
              'probe_sha256': hashlib.sha256(Path(args.probe_local_file or args.probe).read_bytes()).hexdigest() if args.probe_local_file or not args.wsl_distribution else None,
              'source_manifest': json.loads(Path(args.source_manifest).read_text(encoding='utf-8-sig')) if args.source_manifest else None,
              'compatible_cases': sum(case['compatible'] for case in cases), 'total_cases': len(cases),
              'product_public_key': product_public.hex(), 'product_destination': product_destination.hex(),
              'cases': cases, 'reverse_outgoing': reverse}
    Path(args.output).write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding='utf-8')
    print(json.dumps({key: value for key, value in report.items()
                      if key not in ('cases', 'reverse_outgoing', 'product_public_key', 'product_destination', 'probe_command')}, indent=2))
    for case in cases:
        print(case['name'], 'compatible=' + str(case['compatible']),
              'accepted=' + str(case['observed']['accepted']))
    print('reverse_outgoing', json.dumps({key: value for key, value in reverse.items() if key != 'blob'}))
    if args.require_compatible and report['compatible_cases'] != report['total_cases']:
        raise SystemExit(1)


if __name__ == '__main__':
    run()
