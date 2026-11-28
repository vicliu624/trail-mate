"""Create one stable, bounded source copy for the actual PN server target."""
from pathlib import Path
import hashlib,json,shutil,sys
root=Path(sys.argv[1]).resolve()
cache=root/'.codex-build/rns-acceptance/pn-server-custody'
out=cache/'source'
roots=['modules/core_chat','modules/core_sys','modules/core_hostlink/include','modules/core_geocaching/include',
 'platform/linux/common','third_party/rweather_crypto',
 'platform/esp/common/include','platform/esp/arduino_common/include',
 'tests/rns_lxmf_interop/pn_server_custody','tests/rns_lxmf_interop/incoming_durability',
 'tests/rns_lxmf_interop/esp_peer_interop','tests/rns_lxmf_interop/resource_admission']
names=set()
for name in roots:
 for p in (root/name).rglob('*'):
  if p.is_file() and '__pycache__' not in p.parts and p.suffix not in ('.pyc',):
   names.add(p.relative_to(root).as_posix())
names.update([
 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp',
 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_announce_ingestor.cpp',
 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_identity.cpp',
 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_propagation_client.cpp',
 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_propagation_stamp_runtime.cpp',
 'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_propagation_server.cpp',
 'platform/esp/arduino_common/src/storage/sd_record_file_io.cpp',
 'platform/esp/common/src/storage/propagation_custody_file_store.cpp',
 'tests/rns_lxmf_interop/reference_esp_author_recall.py',
 'tests/rns_lxmf_interop/reference_esp_envelope.py',
 'tests/rns_lxmf_interop/reference_esp_link_discovery.py',
 'tests/rns_lxmf_interop/reference_esp_strict_scalar.py',
 'tests/rns_lxmf_interop/requirements-reference.txt'])
for attempt in range(3):
 before={n:hashlib.sha256((root/n).read_bytes()).hexdigest() for n in sorted(names)}
 for n in names:
  dest=out/n
  dest.parent.mkdir(parents=True,exist_ok=True)
  data=(root/n).read_bytes()
  if not dest.exists() or dest.read_bytes()!=data:
   dest.write_bytes(data)
 after={n:hashlib.sha256((root/n).read_bytes()).hexdigest() for n in sorted(names)}
 copied={n:hashlib.sha256((out/n).read_bytes()).hexdigest() for n in sorted(names)}
 if before==after==copied:
  report={'source':str(root),'copy':str(out),'files':before,'stable':True}
  (cache/'copy-manifest.json').write_text(json.dumps(report,indent=2))
  print(f'Stable source copy: {len(names)} files')
  break
else:
 raise RuntimeError('Shared inputs changed during source copy; no build authorized on this snapshot')
