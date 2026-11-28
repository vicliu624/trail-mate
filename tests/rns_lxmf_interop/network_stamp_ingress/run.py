"""Run only the standalone native ingress target from a verified source copy."""
from pathlib import Path
import hashlib
import json
import os
import subprocess
import sys

root = Path(__file__).resolve().parents[3]
cache = root/'.codex-build/rns-acceptance/network_stamp_ingress'
evidence = root/'.tmp/20261112-rns-acceptance/network_stamp_ingress'
evidence.mkdir(parents=True, exist_ok=True)
result_path = evidence/'runs.json'
runs = json.loads(result_path.read_text()) if result_path.exists() else []
attempt = {'steps': [], 'source_head': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip()}
runs.append(attempt)

def persist():
    result_path.write_text(json.dumps(runs, indent=2), encoding='utf-8')

def run(name, command):
    log = evidence/f'run-{len(runs)}-{name}.log'
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')
    process = subprocess.run(command, cwd=root, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    log.write_text(process.stdout, encoding='utf-8')
    attempt['steps'].append({'name': name, 'command': list(map(str, command)), 'exit': process.returncode,
                             'log': log.relative_to(root).as_posix(), 'sha256': hashlib.sha256(log.read_bytes()).hexdigest()})
    persist()
    print(f'{name}: exit {process.returncode}', flush=True)
    if process.returncode:
        print(process.stdout[-9000:], flush=True)
        raise SystemExit(process.returncode)

run('snapshot', [sys.executable, str(Path(__file__).with_name('generate.py')), str(root), str(cache), '--snapshot'])
attempt['freeze'] = json.loads((cache/'input-freeze.json').read_text())
persist()
source = cache/'source/tests/rns_lxmf_interop/network_stamp_ingress'
build = cache/'build'
run('configure', ['cmake', '-S', str(source), '-B', str(build), '-G', 'Ninja'])
run('build', ['cmake', '--build', str(build), '--target', 'network_stamp_ingress', 'network_stamp_linux_compile', 'network_stamp_state_compat', '-j', '4'])
run('test', [str(build/'network_stamp_ingress')])
run('state-compat', [str(build/'network_stamp_state_compat')])
binary = build/'network_stamp_ingress'
attempt['binary_sha256'] = hashlib.sha256(binary.read_bytes()).hexdigest()
attempt['frozen_source_stable'] = all(hashlib.sha256((cache/'source'/name).read_bytes()).hexdigest() == digest
                                      for name, digest in attempt['freeze']['source_sha256'].items())
assert attempt['frozen_source_stable']
persist()
print((evidence/f'run-{len(runs)}-test.log').read_text(), flush=True)
