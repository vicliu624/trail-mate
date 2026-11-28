"""Run only the normal PN server custody target; preserve raw process evidence."""
import argparse, hashlib, json, os, sqlite3, subprocess, time
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument('stage',choices=['build','run'])
p.add_argument('repo',type=Path)
p.add_argument('--build',type=Path,help='Use the current root CI target directory')
p.add_argument('--output',type=Path,help='Keep this CI run in its independent output directory')
a=p.parse_args()
repo=a.repo.resolve()
cache=repo/'.codex-build/rns-acceptance/pn-server-custody'
build=a.build.resolve() if a.build else cache/'build'
evidence=a.output.resolve() if a.output else repo/'.tmp/20261113-pn-server-custody'
evidence.mkdir(parents=True,exist_ok=True)
records=[]
session=str(time.time_ns())
driver_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
def execute(name,command):
    before=time.monotonic()
    stem=name+'-'+session
    with (evidence/(stem+'.stdout.raw')).open('wb') as out, (evidence/(stem+'.stderr.raw')).open('wb') as err:
        result=subprocess.run(command,stdout=out,stderr=err,env={**os.environ,
            'ASAN_OPTIONS':'detect_leaks=1:halt_on_error=1','UBSAN_OPTIONS':'halt_on_error=1:print_stacktrace=1'})
    record={'name':name,'command':command,'returncode':result.returncode,'seconds':time.monotonic()-before,
            'driver_sha256':driver_sha256}
    for stream in ('stdout','stderr'):
        f=evidence/(stem+'.'+stream+'.raw')
        record[stream]={'path':str(f),'bytes':f.stat().st_size,'sha256':hashlib.sha256(f.read_bytes()).hexdigest()}
    records.append(record)
    print(json.dumps(record),flush=True)
    if result.returncode: raise RuntimeError(f'{name} failed; inspect raw output')
try:
    if a.stage=='build':
        # Refresh extraction/source hashes even when only an ordinary .cpp
        # changed and Ninja does not need to rerun CMake automatically.
        execute('server-configure',['cmake','-S',str(cache/'source/tests/rns_lxmf_interop/pn_server_custody'),
                '-B',str(build),'-G','Ninja'])
        execute('server-build',['cmake','--build',str(build),'--target','pn_server_custody','-j','4'])
    else:
        binary=build/'pn_server_custody'
        digest=hashlib.sha256(binary.read_bytes()).hexdigest()
        manifest=json.loads((build/'server_manifest.json').read_text())
        assert manifest['source_sha256']['tests/rns_lxmf_interop/pn_server_custody/run.py']==driver_sha256,'Driver changed after snapshot'
        states=evidence/'state'/digest
        for mode in ('remote','local','bounds','quota','seed','prefix_seed'):
            state=states/mode
            assert not state.exists(),f'Existing test state cannot be overwritten: {state}'
            execute('server-'+mode,[str(binary),mode,str(state)])
            if mode=='bounds':
                captures=[]
                for line in Path(records[-1]['stdout']['path']).read_text().splitlines():
                    if line.startswith('CAPTURE '): captures.append(json.loads(line[8:]))
                assert len(captures)==4,'Missing real Resource proof captures'
                capture_root=states/'captures'
                capture_root.mkdir()
                for capture in captures:
                    (capture_root/(capture['label']+'.json')).write_text(json.dumps(capture,indent=2))
                records[-1]['captures']=[str(capture_root/(c['label']+'.json')) for c in captures]
        execute('server-cold-quota-verify',[str(binary),'quota_verify',str(states/'quota')])
        offer_root=states/'offer-captures'
        offer_root.mkdir()
        for record in records:
            for line in Path(record['stdout']['path']).read_text().splitlines():
                if line.startswith('OFFER_CAPTURE '):
                    capture=json.loads(line[len('OFFER_CAPTURE '):])
                    (offer_root/(capture['label']+'.json')).write_text(json.dumps(capture,indent=2))
        for iteration in range(3):
            execute(f'server-cold-verify-{iteration}',[str(binary),'verify',str(states/'seed')])
        execute('server-cold-prefix-retry',[str(binary),'prefix_verify',str(states/'prefix_seed')])
        for iteration in range(2):
            execute(f'server-cold-remote-verify-{iteration}',[str(binary),'remote_verify',str(states/'prefix_seed')])
        for mode in ('local','seed'):
            db=sqlite3.connect(states/mode/'trailmate.sqlite3')
            assert db.execute('SELECT COUNT(*) FROM chat_messages').fetchone()[0]==1
            assert db.execute('SELECT COUNT(*) FROM chat_reticulum_received_hashes').fetchone()[0]==1
            assert db.execute('SELECT SUM(unread) FROM chat_unread').fetchone()[0]==1
            db.close()
        snapshot=repo if a.build else cache/'source'
        assert all(hashlib.sha256((snapshot/name).read_bytes()).hexdigest()==digest
                   for name,digest in manifest['source_sha256'].items()),'Frozen compiled inputs drifted'
        for name, expected in manifest['generated_files_sha256'].items():
            directories=[build,build/'incoming_fixture',build/'incoming_fixture/peer_fixture']
            if a.build:
                directories.append(Path(manifest['peer_generation_directory']))
            candidates=[directory/name for directory in directories]
            found=next((path for path in candidates if path.is_file()),None)
            assert found is not None and hashlib.sha256(found.read_bytes()).hexdigest()==expected, name
        assert hashlib.sha256(binary.read_bytes()).hexdigest()==digest,'ELF drifted'
finally:
    (evidence/('actual-server-'+a.stage+'-'+session+'.json')).write_text(json.dumps(records,indent=2))
