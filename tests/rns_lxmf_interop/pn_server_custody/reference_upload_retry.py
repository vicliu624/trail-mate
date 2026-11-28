"""Validate actual queued PN retry wire with pinned LXMF1.3/RNS1.6 methods."""
from pathlib import Path
import hashlib,importlib.metadata,json,sys
import RNS
import RNS.Stamps
import RNS.vendor.umsgpack as msgpack
import LXMF.LXStamper as stamper

captures_path=Path(sys.argv[1]).resolve()
stage=sys.argv[2]
assert stage in ('baseline','fixed')
assert importlib.metadata.version('rns')=='1.6.0'
assert importlib.metadata.version('lxmf')=='1.3.0'
files=[Path(stamper.__file__),Path(RNS.Stamps.__file__),Path(__file__)]
before={str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in files}
captures=json.loads(captures_path.read_text())
results=[]
checks=0
for entry in captures:
    wire=bytes.fromhex(entry['wire_hex'])
    canonical=bytes.fromhex(entry['canonical_hex'])
    expected=bytes.fromhex(entry['transient_hex'])
    data=msgpack.unpackb(wire)
    assert len(data)==2 and len(data[1])==1
    stamped=data[1][0]
    transient,actual,value,stamp=stamper.validate_pn_stamp(stamped,entry['cost'])
    domain_ok=transient==expected and actual==canonical and len(stamped)==len(canonical)+32
    expected_ok=stage=='fixed' or entry['label']=='same_node_open_recovery'
    assert domain_ok==expected_ok,(entry['label'],domain_ok,expected_ok)
    assert RNS.Identity.full_hash(canonical)==expected
    checks+=3
    if domain_ok:
        # An outer32 stamp is bound to this exact canonical message. Removing
        # a byte cannot remain this same message even if a random low-cost
        # product were valid in another domain.
        changed=bytearray(stamped)
        changed[16]^=1
        altered_id,altered_data,_,_=stamper.validate_pn_stamp(bytes(changed),entry['cost'])
        assert altered_id!=expected or altered_data!=canonical
        checks+=1
    results.append({'label':entry['label'],'cost':entry['cost'],'wire_bytes':len(wire),
       'canonical_bytes':len(canonical),'stamped_bytes':len(stamped),
       'matches_original_canonical_and_id':domain_ok,'expected':expected_ok,
       'wire_sha256':hashlib.sha256(wire).hexdigest()})
assert len(results)==6
assert before=={str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in files}
report={'stage':stage,'checks':checks,'cases':results,'official_and_probe_sources':before,
 'scope':'Actual native Adapter queue wire decoded with pinned MessagePack and actual LXStamper.validate_pn_stamp. No network, router loop, physical device, decryption, delivery signature, firmware or memory-peak claim.',
 'captures_sha256':hashlib.sha256(captures_path.read_bytes()).hexdigest()}
out=captures_path.with_name('official-result.json')
assert not out.exists()
out.write_text(json.dumps(report,indent=2))
print(json.dumps(report))
