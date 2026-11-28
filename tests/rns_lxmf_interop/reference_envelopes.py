"""Generate independent upstream signature-domain cases; transmit no packets."""
import argparse
import importlib.metadata
import json
from pathlib import Path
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
    # Fixed private material is public test data, never production identity data.
    author = RNS.Identity(create_keys=False)
    recipient = RNS.Identity(create_keys=False)
    assert author.load_private_key(bytes(range(64)))
    assert recipient.load_private_key(bytes(range(64, 128)))
    source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
    destination = RNS.Destination(recipient, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
    RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
    RNS.Identity.remember(bytes(32), destination.hash, recipient.get_public_key())
    cases = []
    for field_name, fields in [('empty', {}), ('optional_unknown', {0x7fff: b'future extension'})]:
        message = LXMF.LXMessage(destination, source, content='Independent upstream signature audit', title='Reference', fields=fields)
        message.timestamp = 1794441600.0
        message.defer_stamp = True
        message.pack()
        base = umsgpack.unpackb(message.packed[96:])
        assert len(base) == 4
        for stamp_name, payload in [('absent', base), ('nil', base + [None]), ('binary', base + [bytes([0x55]) * 32])]:
            # Signature domain is tested independently of stamp-cost validity.
            wire = message.packed[:96] + umsgpack.packb(payload)
            unpacked = LXMF.LXMessage.unpack_from_bytes(wire)
            assert unpacked.signature_validated
            assert unpacked.hash == message.hash
            cases.append({'name': f'{field_name}_{stamp_name}', 'public_key': author.get_public_key()[32:].hex(),
                          'wire': wire.hex(), 'expected_hash': message.hash.hex(), 'expected_valid': True})
        bad = bytearray(message.packed)
        bad[32] ^= 1
        unpacked = LXMF.LXMessage.unpack_from_bytes(bytes(bad))
        assert not unpacked.signature_validated
        cases.append({'name': f'{field_name}_bad_signature', 'public_key': author.get_public_key()[32:].hex(),
                      'wire': bytes(bad).hex(), 'expected_hash': message.hash.hex(), 'expected_valid': False})
    request = ''.join(case['public_key'] + ' ' + case['wire'] + '\n' for case in cases)
    result = subprocess.run((['wsl', '-d', args.wsl_distribution, '--exec'] if args.wsl_distribution else []) + [args.probe], input=request, text=True, encoding='utf-8', errors='replace', capture_output=True, check=True)
    observations = [json.loads(line) for line in result.stdout.splitlines()]
    assert len(observations) == len(cases)
    for case, observed in zip(cases, observations):
        case['observed'] = observed
        case['compatible'] = observed['parsed'] and observed['hash'] == case['expected_hash'] and observed['signature_valid'] == case['expected_valid']
    report = {'source_revision': args.source_revision,
              'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
              'scope': 'Independent envelope signatures and hashes, not radio or whole-ingress certification; binary stamp is not a stamp-cost validity test',
              'compatible_cases': sum(case['compatible'] for case in cases), 'total_cases': len(cases), 'cases': cases}
    Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps({key: value for key, value in report.items() if key != 'cases'}, indent=2))
    for case in cases:
        print(case['name'], 'compatible=' + str(case['compatible']), 'signature=' + str(case['observed']['signature_valid']))
    if args.require_compatible and report['compatible_cases'] != report['total_cases']:
        raise SystemExit(1)


if __name__ == '__main__':
    run()
