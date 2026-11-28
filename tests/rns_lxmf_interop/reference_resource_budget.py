"""Manifest and run the Linux reverse-capacity resource controls."""
import hashlib
import json
from pathlib import Path
import subprocess
from resource_admission.reference_support import configure

reference_run = configure()
args, root, binary = reference_run.args, reference_run.root, reference_run.binary
before, binary_hash = reference_run.before, reference_run.binary_hash
run = subprocess.run(reference_run.command, env=reference_run.environment,
    text=True, encoding='utf-8', errors='replace', capture_output=True)
assert run.returncode == 0, run.stderr
after = {name: hashlib.sha256((root/name).read_bytes()).hexdigest() for name in before}
result = json.loads(next(line for line in run.stdout.splitlines() if line.startswith('{')))
report = dict(native_exit=run.returncode, source_sha256=before, source_stable=before==after,
    source_revision=args.source_revision, invocation=reference_run.invocation, build_provenance=reference_run.build_provenance,
    binary_sha256=binary_hash, binary_stable=binary_hash==hashlib.sha256(binary.read_bytes()).hexdigest(),
    sanitizer_diagnostics_absent=not any(marker in run.stderr for marker in ('runtime error:', 'AddressSanitizer', 'LeakSanitizer')),
    scope='Non-ESP shared LinkManager/resource runtime.2MiB incoming capacity and single/split helper identity/aggregate controls; no Linux full socket/storage or ESP physical-memory claim.', observed=result)
reference_run.output.write_text(json.dumps(report, indent=2), encoding='utf-8')
reference_run.native_log.write_text(run.stdout, encoding='utf-8')
reference_run.stderr_log.write_text(run.stderr, encoding='utf-8')
print(json.dumps({key: report[key] for key in ('native_exit','source_stable','binary_stable','sanitizer_diagnostics_absent','observed')}))
assert before==after and report['binary_stable'] and report['sanitizer_diagnostics_absent']
