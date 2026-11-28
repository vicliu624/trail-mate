"""Official LXMF signatures with nested optional-field MessagePack type coverage."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import struct
import subprocess

import RNS
import LXMF
from RNS.vendor import umsgpack


def wide(value):
    """Produce legal, nonminimal encodings; never use production codec code."""
    if value is None or isinstance(value, bool):
        return umsgpack.packb(value)
    if isinstance(value, int):
        return (b'\xcf' + struct.pack('>Q', value)) if value >= 0 else (b'\xd3' + struct.pack('>q', value))
    if isinstance(value, float):
        compact = struct.pack('>f', value)
        return b'\xca' + compact if struct.unpack('>f', compact)[0] == value else b'\xcb' + struct.pack('>d', value)
    if isinstance(value, bytes):
        return b'\xc6' + struct.pack('>I', len(value)) + value
    if isinstance(value, str):
        raw = value.encode('utf-8')
        return b'\xdb' + struct.pack('>I', len(raw)) + raw
    if isinstance(value, (list, tuple)):
        return b'\xdd' + struct.pack('>I', len(value)) + b''.join(wide(item) for item in value)
    if isinstance(value, dict):
        return b'\xdf' + struct.pack('>I', len(value)) + b''.join(wide(k) + wide(v) for k, v in value.items())
    if isinstance(value, umsgpack.Ext):
        return b'\xc9' + struct.pack('>I', len(value.data)) + struct.pack('>b', value.type) + value.data
    raise TypeError(type(value))


def optional_values():
    return [
        ('nil', None), ('true', True), ('false', False),
        ('positive_fixint', 1), ('uint8', 128), ('uint16', 256), ('uint32', 65536),
        ('uint64', 2**40), ('uint64_max', 2**64 - 1),
        ('negative_fixint', -1), ('int8', -33), ('int16', -129), ('int32', -32769), ('int64', -(2**40)),
        ('int64_min', -(2**63)), ('float32_exact', 1.5), ('float64', 1.1),
        ('negative_zero', -0.0), ('utf8_string', 'future 扩展'), ('binary', bytes(range(256))),
        ('empty_map', {}), ('nested_array', [1, None, True, -129, b'binary', 'text', 1.5]),
        ('nested_map', {'label': [b'binary', 2**40], -1: {0: False, 1: None}}),
        ('map_order', {257: 'first', 1: 'second', 256: 'third'}),
        ('ext1', umsgpack.Ext(42, b'x')), ('ext3', umsgpack.Ext(42, b'xyz')),
        ('ext16', umsgpack.Ext(42, bytes(range(16)))),
    ]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--probe', required=True)
    parser.add_argument('--output', required=True)
    parser.add_argument('--source-revision', required=True)
    parser.add_argument('--require-compatible', action='store_true')
    parser.add_argument('--wsl-distribution')
    parser.add_argument('--source-manifest')
    parser.add_argument('--probe-local-file')
    args = parser.parse_args()
    # Offline signature tests do not initialize a running blackhole-policy service.
    # Suppress only its repeated missing-instance warning, leaving error logging on.
    RNS.loglevel = RNS.LOG_ERROR
    author, recipient = RNS.Identity(create_keys=False), RNS.Identity(create_keys=False)
    assert author.load_private_key(bytes(range(64)))
    assert recipient.load_private_key(bytes(range(64, 128)))
    source = RNS.Destination(author, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
    destination = RNS.Destination(recipient, RNS.Destination.OUT, RNS.Destination.SINGLE, 'lxmf', 'delivery')
    RNS.Identity.remember(bytes(32), source.hash, author.get_public_key())
    RNS.Identity.remember(bytes(32), destination.hash, recipient.get_public_key())
    values = optional_values()
    cases = []

    def check(name, wire, expected):
        reference = LXMF.LXMessage.unpack_from_bytes(wire)
        assert reference.signature_validated == expected, name
        cases.append({'name': name, 'wire': wire.hex(), 'expected_signature_valid': expected,
                      'expected_hash': reference.hash.hex()})

    for name, optional in values:
        message = LXMF.LXMessage(destination, source, title='Typed reference', content='Optional field interoperability', fields={0x7fff: optional})
        message.timestamp = 1.5
        message.defer_stamp = True
        message.pack()
        payload = umsgpack.unpackb(message.packed[96:])
        assert len(payload) == 4
        check(name + ':canonical_four', message.packed, True)
        check(name + ':canonical_fifth', message.packed[:96] + umsgpack.packb(payload + [None]), True)
        nonminimal = wide(payload + [None])
        assert umsgpack.packb(umsgpack.unpackb(nonminimal)[:4]) == message.packed[96:]
        check(name + ':nonminimal_fifth', message.packed[:96] + nonminimal, True)
        raw_four = wide(payload)
        domain = message.packed[:32] + raw_four
        digest = RNS.Identity.full_hash(domain)
        check(name + ':raw_four_signed', message.packed[:32] + author.sign(domain + digest) + raw_four, True)
        check(name + ':raw_four_wrong_canonical_signature', message.packed[:96] + raw_four, False)

    public = author.get_public_key()[32:].hex()
    inputs = ''.join(public + ' ' + case['wire'] + '\n' for case in cases)
    command = [args.probe]
    if args.wsl_distribution:
        command = ['wsl', '-d', args.wsl_distribution, '--exec', 'env',
                   'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1',
                   'UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1', args.probe]
    native = subprocess.run(command, input=inputs.encode('utf-8'), capture_output=True)
    stderr = native.stderr.decode('utf-8', errors='replace')
    Path(args.output).with_suffix('.stderr.log').write_text(stderr, encoding='utf-8')
    if native.returncode:
        Path(args.output).write_text(json.dumps({'source_revision': args.source_revision,
            'probe_exit_code': native.returncode, 'scope': 'Native probe failed; no compatible-case acceptance result',
            'stderr': stderr}, indent=2), encoding='utf-8')
        print(stderr[-5000:])
        raise SystemExit(native.returncode)
    observations = [json.loads(line) for line in native.stdout.decode('utf-8').splitlines()]
    assert len(observations) == len(cases)
    for case, observed in zip(cases, observations):
        case['observed'] = observed
        case['compatible'] = (observed['parsed'] and observed['signature_valid'] == case['expected_signature_valid']
                              and observed['hash'] == case['expected_hash'])
    report = {'source_revision': args.source_revision,
              'oracle': {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')},
              'scope': 'Official LXMF signed optional-field type and canonical-domain matrix. Native codec/domain probe, not complete ingress, recipient stamp policy or device acceptance.',
              'probe_exit_code': native.returncode, 'probe_stderr': stderr,
              'probe_sha256': hashlib.sha256(Path(args.probe_local_file or args.probe).read_bytes()).hexdigest(),
              'source_manifest': json.loads(Path(args.source_manifest).read_text(encoding='utf-8-sig')) if args.source_manifest else None,
              'offline_boundary': 'No running RNS instance; blackhole-policy service is outside this signature/hash test.',
              'compatible_cases': sum(case['compatible'] for case in cases), 'total_cases': len(cases), 'cases': cases}
    Path(args.output).write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps({k: report[k] for k in ('source_revision', 'oracle', 'probe_exit_code', 'compatible_cases', 'total_cases')}))
    if args.require_compatible and report['compatible_cases'] != report['total_cases']:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
