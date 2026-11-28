"""Independent LXMF signing-domain branch and legal MessagePack encoding cases."""
import argparse
import importlib.metadata
import json
from pathlib import Path
import struct
import subprocess

import RNS
import LXMF
from RNS.vendor import umsgpack


def run():
    parser = argparse.ArgumentParser()
    parser.add_argument('--probe', required=True)
    parser.add_argument('--wsl-distribution')
    parser.add_argument('--output', required=True)
    parser.add_argument('--source-revision', required=True)
    parser.add_argument('--require-compatible', action='store_true')
    args = parser.parse_args()
    author = RNS.Identity(create_keys=False)
    recipient = RNS.Identity(create_keys=False)
    assert author.load_private_key(bytes(range(64)))
    assert recipient.load_private_key(bytes(range(64, 128)))
    source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
    destination = RNS.Destination(recipient, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
    RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
    RNS.Identity.remember(bytes(32), destination.hash, recipient.get_public_key())
    cases = []

    def message(timestamp=1.5, fields=None):
        value = LXMF.LXMessage(destination, source, title='Reference', content='Canonical stamp domain 中文', fields=fields)
        value.timestamp = timestamp
        value.defer_stamp = True
        value.pack()
        return value

    def check(name, wire, expected_valid):
        decoded = LXMF.LXMessage.unpack_from_bytes(wire)
        assert decoded.signature_validated == expected_valid, name
        cases.append({'name': name, 'public_key': author.get_public_key()[32:].hex(),
                      'wire': wire.hex(), 'expected_signature_valid': expected_valid,
                      'expected_hash': decoded.hash.hex()})

    base = message()
    values = umsgpack.unpackb(base.packed[96:])
    assert len(values) == 4
    fragments = [umsgpack.packb(value) for value in values]
    nil = b'\xc0'
    array16_five = b'\xdc\x00\x05'
    float32_time = b'\xca' + struct.pack('>f', values[0])
    title_bin16 = b'\xc5' + struct.pack('>H', len(values[1])) + values[1]
    content_bin32 = b'\xc6' + struct.pack('>I', len(values[2])) + values[2]
    empty_map16 = b'\xde\x00\x00'
    check('canonical_four', base.packed, True)
    variants = [
        ('fifth_nil', b'\x95' + b''.join(fragments) + nil),
        ('fifth_array16', array16_five + b''.join(fragments) + nil),
        ('fifth_float32_time', b'\x95' + float32_time + b''.join(fragments[1:]) + nil),
        ('fifth_title_bin16', b'\x95' + fragments[0] + title_bin16 + b''.join(fragments[2:]) + nil),
        ('fifth_content_bin32', b'\x95' + b''.join(fragments[:2]) + content_bin32 + fragments[3] + nil),
        ('fifth_fields_map16', b'\x95' + b''.join(fragments[:3]) + empty_map16 + nil),
        ('fifth_combined_noncanonical', array16_five + float32_time + title_bin16 + content_bin32 + empty_map16 + nil),
    ]
    for name, payload in variants:
        assert umsgpack.unpackb(payload)[:4] == values, name
        wire = base.packed[:96] + payload
        check(name, wire, True)
        assert cases[-1]['expected_hash'] == base.hash.hex(), name

    integer = message(timestamp=1)
    int_values = umsgpack.unpackb(integer.packed[96:])
    assert type(int_values[0]) is int
    payload = b'\x95\xcf' + struct.pack('>Q', 1) + b''.join(umsgpack.packb(value) for value in int_values[1:]) + nil
    check('fifth_uint64_for_small_integer_time', integer.packed[:96] + payload, True)
    assert cases[-1]['expected_hash'] == integer.hash.hex()

    nested = message(fields={0x7fff: [1, b'extension']})
    nested_values = umsgpack.unpackb(nested.packed[96:])
    nested_fields = (b'\xde\x00\x01\xce\x00\x00\x7f\xff\xdc\x00\x02\xce\x00\x00\x00\x01'
                     + b'\xc5\x00\x09extension')
    assert umsgpack.unpackb(nested_fields) == nested_values[3]
    payload = array16_five + b''.join(umsgpack.packb(value) for value in nested_values[:3]) + nested_fields + nil
    check('fifth_nested_unknown_fields_noncanonical', nested.packed[:96] + payload, True)
    assert cases[-1]['expected_hash'] == nested.hash.hex()

    # With four fields upstream retains the original wire bytes in the domain.
    raw_four = b'\xdc\x00\x04' + b''.join(fragments)
    raw_domain = base.packed[:32] + raw_four
    raw_hash = RNS.Identity.full_hash(raw_domain)
    raw_signature = author.sign(raw_domain + raw_hash)
    check('raw_four_array16_valid_signature', base.packed[:32] + raw_signature + raw_four, True)
    assert cases[-1]['expected_hash'] == raw_hash.hex() and raw_hash != base.hash
    check('raw_four_array16_wrong_canonical_signature', base.packed[:96] + raw_four, False)

    raw_scalars = b'\x94' + fragments[0] + title_bin16 + b''.join(fragments[2:])
    raw_domain = base.packed[:32] + raw_scalars
    raw_hash = RNS.Identity.full_hash(raw_domain)
    check('raw_four_bin16_valid_signature', base.packed[:32] + author.sign(raw_domain + raw_hash) + raw_scalars, True)
    broken = bytearray(base.packed[:96] + variants[0][1])
    broken[32] ^= 1
    check('fifth_bad_signature_canonical_hash', bytes(broken), False)

    request = ''.join(case['public_key'] + ' ' + case['wire'] + '\n' for case in cases)
    result = subprocess.run((['wsl', '-d', args.wsl_distribution, '--exec'] if args.wsl_distribution else []) + [args.probe], input=request, text=True, encoding='utf-8', errors='replace', capture_output=True, check=True)
    observations = [json.loads(line) for line in result.stdout.splitlines()]
    assert len(observations) == len(cases)
    for case, observed in zip(cases, observations):
        case['observed'] = observed
        case['compatible'] = (observed['parsed'] and observed['signature_valid'] == case['expected_signature_valid']
                              and observed['hash'] == case['expected_hash'])
    report = {'source_revision': args.source_revision,
              'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
              'scope': 'Actual upstream unpack/signature/hash behavior for legal MessagePack alternatives; native codec/domain probe, not full receive ingress or stamp-cost enforcement',
              'compatible_cases': sum(case['compatible'] for case in cases), 'total_cases': len(cases),
              'probe_exit_code': result.returncode, 'cases': cases}
    Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps({key: value for key, value in report.items() if key != 'cases'}, indent=2))
    for case in cases:
        print(case['name'], 'compatible=' + str(case['compatible']), 'parsed=' + str(case['observed']['parsed']))
    if args.require_compatible and report['compatible_cases'] != report['total_cases']:
        raise SystemExit(1)


if __name__ == '__main__':
    run()
