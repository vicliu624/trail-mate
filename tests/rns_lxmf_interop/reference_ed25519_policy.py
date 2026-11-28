"""Strict S<L oracle; separate from the accepted historical UB-only snapshot."""
import argparse
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path
import random
import shlex
import subprocess
import sys
import types
from unittest.mock import patch

import LXMF
import RNS
from RNS.vendor import umsgpack
from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.backends.openssl.backend import backend
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat

parser=argparse.ArgumentParser()
parser.add_argument('--probe')
parser.add_argument('--probe-local-file')
parser.add_argument('--output',required=True)
parser.add_argument('--source-revision',required=True)
parser.add_argument('--wsl-distribution')
parser.add_argument('--generation-manifest')
parser.add_argument('--corpus-only',action='store_true')
args=parser.parse_args()
root=Path(__file__).resolve().parents[2]
directory=Path(__file__).with_name('ed25519_policy')
output=Path(args.output)
output.parent.mkdir(parents=True,exist_ok=True)
sha=lambda p:hashlib.sha256(Path(p).read_bytes()).hexdigest()
for line in (root/'tests/rns_lxmf_interop/requirements-reference.txt').read_text().splitlines():
    if line.strip() and not line.startswith('#'):
        package,version=line.split('==')
        assert importlib.metadata.version(package)==version,line
order=2**252+27742317777372353535851937790883648493
encode=lambda b:b.hex() if b else '-'
cases=[]


def accepts(pub,sig,msg):
    try:
        Ed25519PublicKey.from_public_bytes(pub).verify(sig,msg)
        return True
    except (ValueError,InvalidSignature): return False


def append(name,op,pub,sig,msg,category,**extra):
    expected=accepts(pub,sig,msg)
    cases.append(dict(name=name,command=f'{op} {pub.hex()} {sig.hex()} {encode(msg)}',expected=str(int(expected)),category=category,**extra))


vectors=json.loads((directory/'../ed25519_arithmetic/rfc8032.json').read_text())['vectors']
rng=random.Random(0x51571C7)
signers=[(v['name'],bytes.fromhex(v['seed']),bytes.fromhex(v['message']),v) for v in vectors]
signers += [(f'random_{i}',rng.randbytes(32),rng.randbytes([0,1,31,32,127,255,1024][i%7]),None) for i in range(128)]
for name,seed,message,vector in signers:
    key=Ed25519PrivateKey.from_private_bytes(seed)
    pub=key.public_key().public_bytes(Encoding.Raw,PublicFormat.Raw)
    sig=key.sign(message)
    if vector: assert pub.hex()==vector['public_key'] and sig.hex()==vector['signature']
    for op in ('sign','mesh_sign'):
        cases.append(dict(name=name+'_'+op,command=f'{op} {seed.hex()} {encode(message)}',expected=pub.hex()+' '+sig.hex(),category='canonical_sign'))
    for op in ('verify','mesh_verify'):
        append(name+'_'+op,op,pub,sig,message,'canonical_verify')
        for scalar in (order-1,order,order+1,2*order-1,2**253-1,2**253,2**256-1,int.from_bytes(sig[32:],'little')+order):
            altered=sig[:32]+scalar.to_bytes(32,'little')
            assert scalar<order or not accepts(pub,altered,message)
            append(name+'_'+op+'_S'+str(scalar),op,pub,altered,message,'scalar_boundary',S=str(scalar))
        bad=sig[:17]+bytes([sig[17]^1])+sig[18:]
        append(name+'_'+op+'_bad_R',op,pub,bad,message,'invalid_signature')

points=json.loads((directory/'point_encodings.json').read_text())['points']
for a in points:
    for r in points:
        for scalar in (0,1,order-1,order,order+1,2**253-1,2**253,2**256-1):
            pub=bytes.fromhex(a['raw'])
            signature=bytes.fromhex(r['raw'])+scalar.to_bytes(32,'little')
            norm=('reject_S_out_of_range' if scalar>=order else 'noncanonical_point_encoding' if 'torsion_' not in a['name'] or 'torsion_' not in r['name'] else 'canonical_low_order_equation')
            append(a['name']+'__'+r['name']+'__S'+str(scalar),'verify',pub,signature,b'Ed25519 policy classification','point_policy',normative_class=norm)

# Exact official packets for the ESP fixture owner. A different report records
# the real accept/announce entry; the native crypto-only pass does not accept it.
RNS.loglevel=RNS.LOG_ERROR
RNS.Transport.owner=types.SimpleNamespace(is_connected_to_shared_instance=True)
RNS.Transport.STAMP_DESTINATIONS=False
RNS.Transport.STAMPS_ENFORCED=False
author=RNS.Identity(create_keys=False)
recipient=RNS.Identity(create_keys=False)
assert author.load_private_key(bytes(range(64))) and recipient.load_private_key(bytes(range(64,128)))
with patch.object(RNS.Transport,'register_destination',lambda d:None):
    source=RNS.Destination(author,RNS.Destination.IN,RNS.Destination.SINGLE,'lxmf','delivery')
destination=RNS.Destination(recipient,RNS.Destination.OUT,RNS.Destination.SINGLE,'lxmf','delivery')
RNS.Identity.remember(bytes(32),source.hash,author.get_public_key())
payload=umsgpack.packb([1.5,b'Title',b'Strict scalar boundary',{}])
prefix=destination.hash+source.hash
digest=hashlib.sha256(prefix+payload).digest()
signature=author.sign(prefix+payload+digest)
altered=signature[:32]+(int.from_bytes(signature[32:],'little')+order).to_bytes(32,'little')
esp=[]
for label,sig,expected in (('canonical',signature,True),('S_plus_L',altered,False)):
    wire=prefix+sig+payload
    official=LXMF.LXMessage.unpack_from_bytes(wire)
    assert official.signature_validated==expected
    for mode in ('known','link','group'):
        for tail in (False,True):
            command=' '.join((mode,author.get_public_key().hex(),source.hash.hex(),destination.hash.hex(),(wire[16:] if tail else wire).hex()))
            esp.append(dict(name=label+'_'+mode+('_tail' if tail else '_full'),kind='envelope',command=command,wire=wire.hex(),expected_queue=expected,upstream_signature_valid=official.signature_validated))
with patch('time.time',return_value=1794441600.0):
    announcement=source.announce(app_data=umsgpack.packb([b'Strict scalar reference',None]),path_response=True,send=False)
    announcement.pack()
packet=RNS.Packet(None,announcement.raw)
assert packet.unpack() and RNS.Identity.validate_announce(packet)
raw=bytearray(announcement.raw)
offset=len(raw)-len(packet.data)+64+10+10+32
raw[offset:offset+32]=(int.from_bytes(raw[offset:offset+32],'little')+order).to_bytes(32,'little')
packet=RNS.Packet(None,bytes(raw))
assert packet.unpack() and not RNS.Identity.validate_announce(packet)
for label,wire,expected in (('canonical',announcement.raw,True),('S_plus_L',bytes(raw),False)):
    esp.append(dict(name=label+'_announce',kind='announce',wire=wire.hex(),expected_accept=expected,upstream_announce_valid=expected))
corpus_path=output.with_suffix('.esp-corpus.json')
corpus_path.write_text(json.dumps(dict(source_revision=args.source_revision,oracle={p:importlib.metadata.version(p) for p in ('rns','lxmf','cryptography')},cases=esp),indent=2)+'\n')
if args.corpus_only:
    print(json.dumps(dict(corpus=str(corpus_path),cases=len(esp))))
    raise SystemExit(0)
assert args.probe and args.probe_local_file
binary=Path(args.probe_local_file)
binary_before=sha(binary)
manifest_path=Path(args.generation_manifest) if args.generation_manifest else binary.parent/'generation_manifest.json'
manifest=json.loads(manifest_path.read_text())
before={name:sha(root/name) for name in manifest['source_sha256']}
assert before==manifest['source_sha256'],'Source changed since configuration'
command=[args.probe]
env=dict(os.environ,WSL_UTF8='1',ASAN_OPTIONS='detect_leaks=1:halt_on_error=1',UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')
if args.wsl_distribution:
    wrapper='import json,subprocess,sys; p=subprocess.run(sys.argv[1:],input=sys.stdin.buffer.read(),capture_output=True); print(json.dumps(dict(exit=p.returncode,stdout=p.stdout.decode(),stderr=p.stderr.decode())))'
    command=['wsl','-d',args.wsl_distribution,'--exec','python3','-c',wrapper,'env','ASAN_OPTIONS='+env['ASAN_OPTIONS'],'UBSAN_OPTIONS='+env['UBSAN_OPTIONS'],args.probe]
payload=''.join(c['command']+'\n' for c in cases)
run=subprocess.run(command,input=payload,text=True,encoding='utf-8',errors='replace',capture_output=True,env=env)
if args.wsl_distribution:
    assert run.returncode==0,run.stderr
    result=json.loads(run.stdout)
    output.with_suffix('.launcher-stderr.log').write_text(run.stderr,encoding='utf-8')
else: result=dict(exit=run.returncode,stdout=run.stdout,stderr=run.stderr)
output.with_suffix('.stderr.log').write_text(result['stderr'],encoding='utf-8')
assert result['exit']==0 and not result['stderr'].strip(),result
lines=result['stdout'].splitlines()
assert len(lines)==len(cases)
for case,actual in zip(cases,lines):
    case['actual']=actual
    assert actual==case['expected'],case
catalog=binary.parent/'compile_commands.json'
if not catalog.is_file():
    # add_subdirectory targets share the root CMake compilation catalog.
    catalog=binary.parent.parent/'compile_commands.json'
entries=[e for e in json.loads(catalog.read_text()) if 'ed25519_policy_probe.dir' in e.get('command','') or 'ed25519_policy_probe.dir' in str(e.get('arguments',[]))]
assert len(entries)==10,len(entries)
objects={}
headers=[root/name for name in before if name.endswith('.h')]


def local_path(name):
    return Path(name[5].upper()+':'+name[6:]) if os.name=='nt' and name.startswith('/mnt/') and name[6]=='/' else Path(name)


for entry in entries:
    tokens=entry.get('arguments') or shlex.split(entry['command'])
    flags=' '.join(tokens)
    assert '-fsanitize=address,undefined' in flags and '-fno-sanitize-recover=all' in flags and '-fno-sanitize=' not in flags
    obj=local_path(entry['directory'])/tokens[tokens.index('-o')+1]
    assert obj.stat().st_mtime_ns>=max(p.stat().st_mtime_ns for p in [local_path(entry['file']),*headers]),obj
    assert binary.stat().st_mtime_ns>=obj.stat().st_mtime_ns,binary
    objects[str(obj)]=sha(obj)
after={name:sha(root/name) for name in before}
assert before==after and sha(binary)==binary_before
report=dict(source_revision=args.source_revision,source_sha256=before,source_stable=True,probe_sha256=binary_before,
            native_exit=result['exit'],native_command=command,invocation=[sys.executable,*sys.argv],
            oracle={p:importlib.metadata.version(p) for p in ('rns','lxmf','cryptography')},openssl=backend.openssl_version_text(),
            compile_commands=entries,compile_commands_sha256=sha(catalog),object_sha256=objects,
            corpus_sha256=hashlib.sha256(payload.encode()).hexdigest(),esp_corpus=str(corpus_path),esp_corpus_sha256=sha(corpus_path),
            boundary='Strict scalar/API and real MeshCore crypto-port acceptance only. Actual ESP entry acceptance is a separate fixture report. Noncanonical point policy remains classified, not changed.',
            passed=len(cases),failed=0,cases=cases)
output.write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(dict(passed=len(cases),failed=0,probe_sha256=binary_before,esp_cases=len(esp))))
