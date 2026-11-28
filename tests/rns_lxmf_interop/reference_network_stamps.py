"""Read-only G01 baseline using existing official fixtures; generates no stamps."""
import argparse
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path
import subprocess
import sys

import RNS

parser = argparse.ArgumentParser()
for name in ('probe', 'probe-local-file', 'source-revision', 'fixture', 'output'):
    parser.add_argument('--'+name, required=True)
parser.add_argument('--wsl-distribution')
args = parser.parse_args()
assert importlib.metadata.version('rns') == '1.6.0'
root = Path(__file__).resolve().parents[2]
binary = Path(args.probe_local_file)
fixture_path = Path(args.fixture)
fixture = json.loads(fixture_path.read_text(encoding='utf-8-sig'))
manifest = json.loads((binary.parent/'generation_manifest.json').read_text(encoding='utf-8-sig'))
before = {name: hashlib.sha256((root/name).read_bytes()).hexdigest() for name in manifest['source_sha256']}
assert before == manifest['source_sha256']
before[Path(__file__).relative_to(root).as_posix()] = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
binary_hash = hashlib.sha256(binary.read_bytes()).hexdigest()
inputs = ['announce '+fixture['announce'][name] for name in ('stamped_frame','unstamped_frame','bad_stamp_frame')]
inputs += ['path '+fixture['announce']['destination']+' '+fixture['path_request']['tag'], 'link '+fixture['link_request']['frame']]
command = [args.probe]
environment = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
if args.wsl_distribution:
    command = ['wsl', '-d', args.wsl_distribution, '--exec', 'env', 'ASAN_OPTIONS='+environment['ASAN_OPTIONS'], 'UBSAN_OPTIONS='+environment['UBSAN_OPTIONS'], *command]
run = subprocess.run(command, env=environment, input='\n'.join(inputs)+'\n', text=True, encoding='utf-8', errors='replace', capture_output=True)
assert run.returncode == 0, run.stderr
observed = [json.loads(line) for line in run.stdout.splitlines() if line.startswith('{')]
assert len(observed) == 5

def packet(wire):
    result = RNS.Packet(None, bytes.fromhex(wire))
    assert result.unpack()
    return result

RNS.Transport.STAMPS_ENABLED = True
RNS.Transport.STAMPS_ENFORCED = True
cost = fixture['test_cost']
upstream = [bool(RNS.Identity.validate_announce(packet(fixture['announce'][name]), required_value=cost))
            for name in ('stamped_frame','unstamped_frame','bad_stamp_frame')]
assert upstream == [True,False,False]
assert all(item['signature_and_destination_valid'] for item in observed[:3])
assert observed[0]['app_data'].startswith(fixture['announce']['application_data'])
assert observed[0]['app_size'] == len(bytes.fromhex(fixture['announce']['application_data'])) + 18
assert observed[3]['payload_size'] == 32
assert RNS.Transport.parse_path_request(packet(observed[3]['frame']).data)[1] is None
assert observed[4]['link_id'] == RNS.Link.link_id_from_lr_packet(packet(fixture['link_request']['frame'])).hex()
after = {name: hashlib.sha256((root/name).read_bytes()).hexdigest() for name in before}
report = dict(source_revision=args.source_revision, invocation=[sys.executable,*sys.argv], native_exit=run.returncode,
    source_sha256=before, source_stable=before==after, binary_sha256=binary_hash, binary_stable=binary_hash==hashlib.sha256(binary.read_bytes()).hexdigest(),
    reused_fixture_sha256=hashlib.sha256(fixture_path.read_bytes()).hexdigest(), reused_fixture=str(fixture_path),
    upstream_enforced_announce_results=upstream, observed=observed,
    gaps=dict(announce_extension_left_in_application_data=True, unstamped_enforcement_policy_absent=True,
              bad_stamp_signature_still_accepted_by_shared_verifier=True, current_path_transport_id_and_stamp_omitted=True),
    existing_positive=dict(current_stamped_key_link_request_hashing_compatible=True),
    sanitizer_diagnostics_absent=not any(marker in run.stderr for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer')),
    scope='READ-ONLY BASELINE, not G01 acceptance. Actual shared AnnounceVerifier with OpenSSL Ed25519 signature callback, parseAnnounce, legacy buildPathRequest and computeLinkRequestId. Existing official RNS1.6.0 fixtures reused unchanged, no stamp generator duplicated. Does not execute complete ESP/Linux transport ingress, enforcement policy or LR key-job lifecycle.')
output = Path(args.output); output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report,indent=2),encoding='utf-8')
output.with_suffix('.native.log').write_text(run.stdout,encoding='utf-8')
output.with_suffix('.stderr.log').write_text(run.stderr,encoding='utf-8')
print(json.dumps({key:report[key] for key in ('native_exit','source_stable','binary_stable','gaps','existing_positive','sanitizer_diagnostics_absent')}))
assert report['source_stable'] and report['binary_stable'] and report['sanitizer_diagnostics_absent']
