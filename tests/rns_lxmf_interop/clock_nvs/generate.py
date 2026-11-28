import hashlib
import json
from pathlib import Path
import sys

root, build = map(Path, sys.argv[1:])
path = root / 'platform/esp/common/include/platform/esp/common/settings_store_impl.h'
source = path.read_text(encoding='utf-8')

def extract(signature):
    start = source.index(signature)
    pos = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[pos] == '{') - (source[pos] == '}')
        pos += 1
    return source[start:pos] + '\n'

helpers = ''.join(extract(name) for name in ('inline bool open_namespace(', 'inline bool commit_and_close(', 'inline bool erase_key_if_present('))
(build / 'helpers.inc').write_text(helpers, encoding='utf-8')
(build / 'provider.inc').write_text(extract('bool put_blob(') + extract('BlobReadResult read_blob_into('), encoding='utf-8')
paths = [path, root / 'modules/core_sys/include/platform/ui/reticulum_announce_clock.h',
         root / 'modules/core_sys/include/platform/ui/reticulum_announce_clock_types.h',
         root / 'modules/core_sys/include/sys/epoch_policy.h',
         root / 'modules/core_sys/include/platform/ui/settings_store.h', Path(__file__),
         Path(__file__).with_name('main.cpp'), Path(__file__).with_name('CMakeLists.txt')]
manifest = {'source_sha256': {name.relative_to(root).as_posix(): hashlib.sha256(name.read_bytes()).hexdigest() for name in paths},
            'generated_sha256': {name: hashlib.sha256((build / name).read_bytes()).hexdigest() for name in ('helpers.inc', 'provider.inc')}}
(build / 'generation_manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
