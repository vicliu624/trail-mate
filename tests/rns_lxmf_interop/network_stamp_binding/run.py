"""Run the isolated post-snapshot activation probe without a shared archive."""
from pathlib import Path
import hashlib
import json
import os
import subprocess
import sys
sys.stdout.reconfigure(encoding='utf-8',errors='replace')

root = Path(__file__).resolve().parents[3]
cache = root/'.codex-build/rns-acceptance/network_stamp_binding'
evidence = root/'.tmp/20261112-rns-acceptance/network_stamp_binding'
evidence.mkdir(parents=True,exist_ok=True)
output = evidence/'runs.json'
runs = json.loads(output.read_text()) if output.exists() else []
row = {'steps':[], 'head':subprocess.check_output(['git','rev-parse','HEAD'],cwd=root,text=True).strip()}; runs.append(row)

def run(name, command):
    process = subprocess.run(command,cwd=root,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,encoding='utf-8',errors='replace')
    log = evidence/f'run-{len(runs)}-{name}.log'; log.write_text(process.stdout,encoding='utf-8')
    row['steps'].append({'name':name,'command':command,'exit':process.returncode,'log':str(log.relative_to(root)),
                         'sha256':hashlib.sha256(log.read_bytes()).hexdigest()})
    output.write_text(json.dumps(runs,indent=2),encoding='utf-8'); print(f'{name}: exit {process.returncode}',flush=True)
    if process.returncode: print(process.stdout[-10000:],flush=True); raise SystemExit(process.returncode)

def native(name,command):
    run(name,(['wsl','-d','Ubuntu-24.04','--'] if os.name=='nt' else [])+
        ['env','ASAN_OPTIONS=detect_leaks=1:halt_on_error=1','UBSAN_OPTIONS=halt_on_error=1']+command)

def linux(path):
    text = Path(path).resolve().as_posix(); return '/mnt/'+text[0].lower()+text[2:] if os.name=='nt' else text

run('snapshot',[sys.executable,str(Path(__file__).with_name('generate.py')),str(root),str(cache),'--snapshot'])
row['freeze'] = json.loads((cache/'input-freeze.json').read_text()); output.write_text(json.dumps(runs,indent=2),encoding='utf-8')
build = cache/'build'
native('configure',['cmake','-S',linux(cache/'source/tests/rns_lxmf_interop/network_stamp_binding'),'-B',linux(build),'-G','Ninja'])
native('build',['cmake','--build',linux(build),'--target','network_stamp_binding','network_stamp_binding_compile','-j','4'])
native('test',[linux(build/'network_stamp_binding')])
row['binary_sha256'] = hashlib.sha256((build/'network_stamp_binding').read_bytes()).hexdigest()
row['source_stable'] = all(hashlib.sha256((cache/'source'/p).read_bytes()).hexdigest()==h for p,h in row['freeze']['source_sha256'].items())
assert row['source_stable']; output.write_text(json.dumps(runs,indent=2),encoding='utf-8')
print((evidence/f'run-{len(runs)}-test.log').read_text(),flush=True)
