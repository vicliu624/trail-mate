"""Official offline validation of actual native identity-name packets."""
import hashlib
import importlib.metadata
import json
from pathlib import Path
from types import SimpleNamespace
import LXMF
import RNS

root = Path(__file__).resolve().parents[2]
result_path = root / '.codex-build/user-identity-policy/packets/result.json'
original = result_path.read_bytes()
result = json.loads(original)
assert result['native_exit'] == 0 and not result['stderr'] and result['source_stable']
oracle = {name: importlib.metadata.version(name) for name in ('rns', 'lxmf', 'cryptography')}
assert oracle == dict(rns='1.6.0', lxmf='1.3.0', cryptography='46.0.6')
RNS.loglevel = RNS.LOG_ERROR
RNS.Transport.owner = SimpleNamespace(is_connected_to_shared_instance=True)
RNS.Transport.STAMPS_ENABLED = True
RNS.Transport.STAMPS_ENFORCED = False
expected = [name for name in ('Anonymous Peer', 'Cardputer Zero', 'Anonymous Peer', 'TM-BEEF', '伙伴🙂') for _ in range(2)]
cases = []
for wire, name in zip(result['wires'], expected, strict=True):
    packet = RNS.Packet(None, bytes.fromhex(wire))
    assert packet.unpack() and packet.packet_type == RNS.Packet.ANNOUNCE
    assert RNS.Identity.validate_announce(packet)
    observed = LXMF.display_name_from_app_data(packet.data[148:])
    assert observed == name, (observed, name)
    cases.append(dict(valid=True, name=name, destination=packet.destination_hash.hex(),
                      packet_sha256=hashlib.sha256(packet.raw).hexdigest()))
assert original == result_path.read_bytes()
report = dict(passed=len(cases), oracle=oracle, cases=cases,
              native_result_sha256=hashlib.sha256(original).hexdigest(), scope=__doc__)
(result_path.parent / 'official-result.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(dict(passed=len(cases), oracle=oracle)))
