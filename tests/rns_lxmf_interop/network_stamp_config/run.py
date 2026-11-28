"""Run only the C configuration targets from one immutable local source copy."""
from pathlib import Path
import hashlib
import json
import os
import subprocess
import sys

root = Path(__file__).resolve().parents[3]
cache = root/'.codex-build/rns-acceptance/network_stamp_config'
evidence = root/'.tmp/20261112-rns-acceptance/network_stamp_config'
evidence.mkdir(parents=True, exist_ok=True)
result_path = evidence/'runs.json'
runs = json.loads(result_path.read_text()) if result_path.exists() else []
attempt = {'steps': [], 'source_head': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip()}
runs.append(attempt)

def persist():
    result_path.write_text(json.dumps(runs, indent=2), encoding='utf-8')

def run(name, command):
    log = evidence/f'run-{len(runs)}-{name}.log'
    process = subprocess.run(command, cwd=root, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8', errors='replace')
    log.write_text(process.stdout, encoding='utf-8')
    attempt['steps'].append({'name': name, 'command': list(map(str, command)), 'exit': process.returncode,
                            'log': log.relative_to(root).as_posix(), 'sha256': hashlib.sha256(log.read_bytes()).hexdigest()})
    persist()
    print(f'{name}: exit {process.returncode}', flush=True)
    if process.returncode:
        print(process.stdout[-10000:], flush=True)
        raise SystemExit(process.returncode)

def linux(path):
    path = Path(path).resolve().as_posix()
    return '/mnt/'+path[0].lower()+path[2:] if os.name == 'nt' else path

def native(name, command):
    prefix = ['wsl', '-d', 'Ubuntu-24.04', '--'] if os.name == 'nt' else []
    run(name, prefix+['env', 'ASAN_OPTIONS=detect_leaks=1:halt_on_error=1', 'UBSAN_OPTIONS=halt_on_error=1']+command)

run('snapshot', [sys.executable, str(Path(__file__).with_name('generate.py')), str(root), str(cache), '--snapshot'])
attempt['freeze'] = json.loads((cache/'input-freeze.json').read_text())
persist()
source = cache/'source/tests/rns_lxmf_interop/network_stamp_config'
build = cache/'build'
native('configure', ['cmake', '-S', linux(source), '-B', linux(build), '-G', 'Ninja'])
targets = ['network_stamp_config', 'network_stamp_records_compat', 'network_stamp_esp_records', 'network_stamp_full_document']
native('build', ['cmake', '--build', linux(build), '--target', *targets, '-j', '4'])
for target in targets:
    native(target, [linux(build/target)])
native('cold-write', [linux(build/'network_stamp_config'), '--write', linux(cache/'cold-config.tms')])
native('cold-read', [linux(build/'network_stamp_config'), '--read', linux(cache/'cold-config.tms')])
attempt['binary_sha256'] = {name: hashlib.sha256((build/name).read_bytes()).hexdigest() for name in targets}
attempt['frozen_source_stable'] = all(hashlib.sha256((cache/'source'/name).read_bytes()).hexdigest() == digest
                                      for name, digest in attempt['freeze']['source_sha256'].items())
assert attempt['frozen_source_stable']
persist()
print((evidence/f'run-{len(runs)}-network_stamp_config.log').read_text(), flush=True)
