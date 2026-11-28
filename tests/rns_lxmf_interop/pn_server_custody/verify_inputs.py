"""Verify the manifest against the actual target's compiler dependency graph."""
from pathlib import Path
import hashlib,json,subprocess,sys
repo=Path(sys.argv[1]).resolve()
cache=repo/'.codex-build/rns-acceptance/pn-server-custody'
snapshot=cache/'source'
build=cache/'build'
manifest=json.loads((build/'server_manifest.json').read_text())
commands=json.loads((build/'compile_commands.json').read_text())
files=set()
for command in commands:
 if 'pn_server_custody.dir' in command['command']:
  path=Path(command['file']).resolve()
  assert path.is_relative_to(snapshot),path
  files.add(path.relative_to(snapshot).as_posix())
  assert '-fsanitize=address,undefined' in command['command'],path
  if path.suffix=='.c':
   assert 'ed25519' in path.as_posix(),path
deps=subprocess.run(['ninja','-t','deps'],cwd=build,capture_output=True,check=True)
for line in deps.stdout.decode().splitlines():
 if line.startswith('    /'):
  path=Path(line.strip()).resolve()
  if path.is_relative_to(snapshot): files.add(path.relative_to(snapshot).as_posix())
missing=sorted(files-manifest['source_sha256'].keys())
assert not missing,missing
hashes={name:hashlib.sha256((snapshot/name).read_bytes()).hexdigest() for name in sorted(files)}
assert all(manifest['source_sha256'][name]==value for name,value in hashes.items())
report={'compiled_or_included_files':hashes,'compiled_target_commands':sum(
 'pn_server_custody.dir' in c['command'] for c in commands),'all_commands_sanitized':True,
 'manifest_sources':len(manifest['source_sha256'])}
out=repo/'.tmp/20261113-pn-server-custody/actual-compiler-inputs.json'
out.write_text(json.dumps(report,indent=2))
print(json.dumps({'compiled_commands':report['compiled_target_commands'],'actual_compiler_files':len(files),
 'manifest_sources':report['manifest_sources'],'missing':missing}))
