"""Actual native worker wire -> official Link -> enforcing LXMF recipient.

The software radio, clock, link registration and packet carrier are explicit
collaborators. The router's original lxmf_delivery implementation enforces the
stamp and uses the real SQLite LXMFStore; link proof is never acceptance proof.
"""
import argparse
import hashlib
import importlib
import importlib.metadata
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
import time
import types
from unittest.mock import patch

import LXMF
import RNS
from LXMF.LXMRouter import LXMRouter
from LXMF.Storage import LXMFStore
from RNS.vendor import umsgpack

parser = argparse.ArgumentParser()
parser.add_argument("--probe", type=Path, required=True)
parser.add_argument("--output", type=Path, required=True)
parser.add_argument("--source-manifest", type=Path, required=True)
parser.add_argument("--compile-commands", type=Path, required=True)
args = parser.parse_args()
root = Path(__file__).resolve().parents[3]
source_manifest = json.loads(args.source_manifest.read_text())
assert source_manifest.get("eligible_for_replay") is True, "Runtime handoff is not eligible for replay"
revision = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip()
tree = subprocess.check_output(["git", "rev-parse", "HEAD^{tree}"], cwd=root, text=True).strip()
assert len(source_manifest["source_revision"]) == 40 and revision == source_manifest["source_revision"]
assert tree == source_manifest["source_tree"]
def material_path(value):
    value = str(value).replace("\\", "/")
    if len(value) > 2 and value[1:3] == ":/": value = "/mnt/" + value[0].lower() + value[2:]
    path = Path(value)
    return path if path.is_absolute() else root / path
def check_artifact(value, require_size=False):
    path = material_path(value["path"])
    assert path.is_file(), str(path)
    data = path.read_bytes()
    assert hashlib.sha256(data).hexdigest() == value["sha256"], str(path)
    if require_size: assert isinstance(value["bytes"], int)
    if "bytes" in value: assert len(data) == value["bytes"], str(path)
    return path
archive = source_manifest["runtime_archive"]
assert archive["target"] == "linux_ratchet_runtime"
archive_path = check_artifact(archive, True)
command_binding = source_manifest["compile_commands"]
assert check_artifact(command_binding).resolve() == args.compile_commands.resolve()
executable_binding = source_manifest["executables"]["f02_postage_sender"]
assert check_artifact(executable_binding, True).resolve() == args.probe.resolve()
map_path = check_artifact(executable_binding["map"], True)
link_map = map_path.read_text(errors="replace")
assert archive_path.name in link_map and "linux_mesh_worker.cpp.o" in link_map
assert "encodePropagatedEnvelope" in link_map and "__wrap_" in link_map
source_expected = source_manifest["source_sha256"]
assert source_expected and all(isinstance(value, str) for value in source_expected.values())
def source_hashes():
    return {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in source_expected}
assert source_hashes() == source_expected, "Source differs from coordinated runtime freeze"
manifest_before = hashlib.sha256(args.source_manifest.read_bytes()).hexdigest()
commands_before = hashlib.sha256(args.compile_commands.read_bytes()).hexdigest()
commands = json.loads(args.compile_commands.read_text())
compile_closure = [value for value in commands if
    "linux_ratchet_runtime.dir" in value.get("command", " ".join(value.get("arguments", []))) or
    "f02_postage_sender.dir" in value.get("command", " ".join(value.get("arguments", [])))]
assert compile_closure and any(value["file"].endswith("linux_mesh_worker.cpp") for value in compile_closure)
assert any(value["file"].endswith("probe_sender.cpp") for value in compile_closure)
assert all("-fsanitize=address,undefined" in value.get("command", " ".join(value.get("arguments", [])))
           for value in compile_closure)
epoch = 1794441600
runtime = types.SimpleNamespace(is_connected_to_shared_instance=False,
    is_blackholed=lambda identity_hash: False, get_packet_rssi=lambda packet_hash: None,
    get_packet_snr=lambda packet_hash: None, get_packet_q=lambda packet_hash: None)
interface = types.SimpleNamespace(HW_MTU=500, reports_phy_stats=False, destination_cost=0)
oracle_modules = [importlib.import_module(name) for name in
    ("RNS.Link", "RNS.Stamps", "LXMF.LXMessage", "LXMF.LXMRouter", "LXMF.Storage")]
oracle_before = {str(Path(module.__file__)): hashlib.sha256(Path(module.__file__).read_bytes()).hexdigest()
                 for module in oracle_modules}
versions = {name: importlib.metadata.version(name) for name in ("rns", "lxmf", "cryptography")}
assert versions == {"rns": "1.6.0", "lxmf": "1.3.0", "cryptography": "50.0.0"}
binary_before = hashlib.sha256(args.probe.read_bytes()).hexdigest()
cases, runs, transcript = [], [], []

class RNodeCarrier:
    """Declared physical-air collaborator: one header and at most two fragments."""
    def __init__(self):
        self.sequence = 0
        self.pending = None
    def encode(self, wire):
        assert 0 < len(wire) <= 508
        header = bytes([(self.sequence << 4) | (1 if len(wire) > 254 else 0)])
        self.sequence = (self.sequence + 1) & 15
        return [header + wire[start:start + 254] for start in range(0, len(wire), 254)]
    def decode(self, packets):
        frames = []
        for air in packets:
            assert 1 < len(air) <= 255 and not air[0] & 0x0e
            sequence, payload = air[0] >> 4, air[1:]
            if not air[0] & 1:
                self.pending = None
                frames.append(payload)
            elif self.pending is None or self.pending[0] != sequence:
                self.pending = (sequence, payload)
            else:
                assert len(self.pending[1]) + len(payload) <= 508
                frames.append(self.pending[1] + payload)
                self.pending = None
        return frames

class Native:
    def __init__(self, directory, errors):
        self.air = RNodeCarrier()
        self.process = subprocess.Popen([str(args.probe.resolve()), str(directory)], stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, stderr=errors, text=True, encoding="utf-8",
            env=dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1",
                     UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1"))
        ready = self.read("READY")
        self.public, self.destination = bytes.fromhex(ready[1]), bytes.fromhex(ready[2])
        source = RNS.Identity(create_keys=False)
        assert source.load_public_key(self.public)
        RNS.Identity.remember(bytes(32), self.destination, self.public)
    def read(self, prefix):
        while True:
            line = self.process.stdout.readline()
            assert line, ("native EOF", self.process.poll(), prefix)
            transcript.append({"native": line.rstrip()})
            fields = line.split()
            if fields and fields[0] == prefix:
                return fields
    def request(self, line, prefix=None):
        requests = [line]
        if line.startswith("RX "):
            requests = ["RX " + air.hex() for air in self.air.encode(bytes.fromhex(line[3:]))]
        for request in requests:
            transcript.append({"request": request})
            self.process.stdin.write(request + "\n"); self.process.stdin.flush()
            response = self.read(prefix or line.split()[0])
        return response
    def poll(self, milliseconds=100):
        fields = self.request(f"POLL {milliseconds}", "FRAMES")
        count = int(fields[1])
        frames = self.air.decode([bytes.fromhex(value) for value in fields[2:2 + count]])
        assert fields[2 + count] == "OUT"
        outcomes = fields[4 + count:]
        assert len(outcomes) == int(fields[3 + count])
        return frames, outcomes
    def stop(self):
        stopped = self.request("STOP", "STOP")
        self.process.stdin.close()
        remainder = self.process.stdout.read()
        code = self.process.wait()
        runs.append({"exit": code, "remaining_stdout": remainder, "shutdown_outcomes": stopped})
        assert code == 0
        return stopped

def packet(raw, owner=None):
    value = RNS.Packet(None, raw)
    assert value.unpack()
    value.receiving_interface = interface
    if isinstance(owner, RNS.Link): value.link = owner
    elif owner is not None: value.destination = owner
    return value

def announce(destination, cost, fractional=True):
    import time as emission_clock
    from unittest.mock import patch as emission_patch
    payload = [b"Official enforcing recipient", None if cost is None else int(cost)]
    if fractional: payload += [None, cost]
    # Each real producer update needs a later signed emission second. Keep the
    # native trusted clock fixed so expiry controls do not inherit this clock.
    previous = getattr(destination, "_f02_emitted_s", 0)
    emitted = max(int(emission_clock.time()), previous + 1)
    with emission_patch("time.time", return_value=float(emitted)):
        value = destination.announce(app_data=umsgpack.packb(payload), path_response=True, send=False)
    value.pack()
    observed = packet(value.raw)
    assert int.from_bytes(observed.data[79:84], "big") == emitted and emitted > previous
    application = observed.data[148 + (32 if observed.context_flag == RNS.Packet.FLAG_SET else 0):]
    assert application == umsgpack.packb(payload), "Official path-response cache returned older application data"
    assert RNS.Identity.validate_announce(observed)
    destination._f02_emitted_s = emitted
    transcript.append({"official_announce": {"emitted_s": emitted, "delivery_cost": cost,
        "application_hex": application.hex(), "wire_hex": value.raw.hex()}})
    return value.raw

def await_policy(native, destination, state, q8):
    for _ in range(50):
        value = native.request("STATE " + destination.hash.hex())
        if value[1:4] == ["1", str(state), str(q8)]:
            return value
        native.poll(100)
    raise AssertionError(("verified announce policy not projected", value))

with tempfile.TemporaryDirectory(prefix="f02-real-sender-") as temporary, tempfile.TemporaryFile() as errors:
    folder = Path(temporary)
    native = None
    try:
        with patch.object(RNS.Transport, "register_destination", lambda destination: None), \
             patch.object(RNS.Transport, "register_link", lambda link: None), \
             patch.object(RNS.Link, "start_watchdog", lambda self: None), \
             patch.object(RNS.Reticulum, "get_instance", return_value=runtime), \
             patch("time.time", return_value=float(epoch)):
            recipient = RNS.Identity(create_keys=False)
            assert recipient.load_private_key(bytes(range(64)))
            destination = RNS.Destination(recipient, RNS.Destination.IN, RNS.Destination.SINGLE, "lxmf", "delivery")
            store = LXMFStore(str(folder / "official.sqlite"))
            router = LXMRouter.__new__(LXMRouter)
            router.store = store
            router._enforce_stamps = True
            router.delivery_destinations = {destination.hash: destination}
            router.ignored_list = []
            router.backchannel_links = {}
            router.incoming_delivery_resource_lock = threading.Lock()
            router.incoming_delivery_resources = {}
            router.delivery_per_transfer_limit = 1000
            accepted, enforcement = [], []
            callback = threading.Event()
            def delivered(message):
                accepted.append(message)
                callback.set()
            router._LXMRouter__delivery_callback = delivered
            original_delivery = router.lxmf_delivery
            def observe_delivery(*arguments, **keywords):
                result = original_delivery(*arguments, **keywords)
                enforcement.append({"accepted": result, "wire_sha256": hashlib.sha256(arguments[0]).hexdigest()})
                return result
            router.lxmf_delivery = observe_delivery
            emitted = []
            def send(value):
                value.pack(); emitted.append(bytes(value.raw))
            links = {}
            native = Native(folder / "native", errors)
            with patch.object(RNS.Packet, "send", send):
                for cost, text in [(3.25, "Fractional recipient"), (0, "Explicit zero recipient"), (None, "None clears cost")]:
                    destination.stamp_cost = cost
                    wire = announce(destination, cost)
                    native.request("RX " + wire.hex())
                    state = await_policy(native, destination, 1 if cost is None else 2, 0 if cost is None else int(cost * 256))
                    native.poll(100)
                    message_id = int(native.request("SEND " + destination.hash.hex() + " " + text.encode().hex())[2])
                    before = len(accepted)
                    callback.clear()
                    native_frames, outcomes = [], []
                    # This bound belongs to the normal acceptance fixture; no
                    # build or production task is terminated by this deadline.
                    for _ in range(450):
                        frames, reported = native.poll(100)
                        native_frames.extend(frame.hex() for frame in frames)
                        outcomes.extend(reported)
                        for raw in frames:
                            value = packet(raw)
                            if value.packet_type == RNS.Packet.LINKREQUEST and value.destination_hash == destination.hash:
                                value.destination = destination
                                link = RNS.Link.validate_request(destination, value.data, value)
                                assert link is not None and link.status == RNS.Link.HANDSHAKE
                                router.delivery_link_established(link)
                                links[link.link_id] = link
                            elif value.destination_type == RNS.Destination.LINK and value.destination_hash in links:
                                link = links[value.destination_hash]
                                value.link = link
                                if value.context == RNS.Packet.LRRTT: link.rtt_packet(value)
                                else: link.receive(value)
                        while emitted:
                            native.request("RX " + emitted.pop(0).hex())
                        if len(accepted) == before + 1: break
                    assert len(accepted) == before + 1, (cost, native_frames, outcomes, enforcement)
                    message = accepted[-1]
                    assert message.signature_validated and message.destination_hash == destination.hash
                    assert message.source_hash == native.destination and message.content.decode() == text
                    assert message.stamp is None if cost is None else len(message.stamp) == 32
                    if cost is not None:
                        assert message.stamp_checked and message.stamp_valid
                        # Same signature/hash, no fifth element: actual enforcing
                        # router must drop it before touching its delivered store.
                        unpacked = umsgpack.unpackb(message.packed[LXMF.LXMessage.DESTINATION_LENGTH * 2 + LXMF.LXMessage.SIGNATURE_LENGTH:])
                        stripped = message.packed[:96] + umsgpack.packb(unpacked[:4])
                        count = len(accepted)
                        assert not router.lxmf_delivery(stripped, RNS.Destination.LINK, allow_duplicate=True)
                        assert len(accepted) == count
                    cases.append({"cost": cost, "policy": state, "message_request_id": message_id,
                        "message_hash": message.hash.hex(), "stamp": None if message.stamp is None else message.stamp.hex(),
                        "official_signature_valid": message.signature_validated, "official_stamp_valid": message.stamp_valid,
                        "official_callback_count": len(accepted), "native_frames": native_frames, "outcomes": outcomes})
                native.stop(); native = None
                # A cold native process reopens the actual global provider and
                # must still distinguish the persisted explicit None policy.
                native = Native(folder / "native", errors)
                recalled = native.request("STATE " + destination.hash.hex())
                assert recalled[1:4] == ["1", "1", "0"], recalled
                native.stop(); native = None
                # Actual worker cancellation controls: each starts real 3000-
                # round work, then changes one live dependency before completion.
                for control in ("generation", "cost", "utc_expiry", "shutdown"):
                    native = Native(folder / ("cancel-" + control), errors)
                    destination.stamp_cost = 3.25
                    native.request("RX " + announce(destination, 3.25).hex())
                    await_policy(native, destination, 2, 832)
                    request = native.request("SEND " + destination.hash.hex() + " " + control.encode().hex())
                    message_id = request[2]
                    frames, outcomes = native.poll(100)
                    assert not any(packet(raw).packet_type == RNS.Packet.LINKREQUEST for raw in frames)
                    if control == "generation": native.request("CONFIG")
                    elif control == "cost": native.request("RX " + announce(destination, 4.25).hex())
                    elif control == "utc_expiry": native.request("EPOCH " + str(epoch + 45 * 86400 + 1))
                    if control != "shutdown":
                        for _ in range(20):
                            received, reported = native.poll(100)
                            frames += received; outcomes += reported
                            if any(value.startswith(message_id + ":3:") for value in outcomes): break
                        assert any(value.startswith(message_id + ":3:") for value in outcomes), (control, outcomes)
                        assert not any(packet(raw).packet_type == RNS.Packet.LINKREQUEST and
                            packet(raw).destination_hash == destination.hash for raw in frames), control
                    stopped = native.stop(); native = None
                    if control == "shutdown":
                        assert stopped[:3] == ["STOP", "0", "OUT"]
                        assert len(stopped[4:]) == int(stopped[3])
                        assert sum(value.startswith(message_id + ":3:") for value in stopped[4:]) == 1, stopped
                    cases.append({"control": control, "cancelled_without_dispatch": True, "outcomes": outcomes})
                assert destination.enable_ratchets(str(folder / "official-ratchets"))
                assert destination.enforce_ratchets()
                # The new prepared encoder ABI is observed, with every argument
                # forwarded unchanged to the original production implementation.
                # These are distinct from the older text-encoder acceptance.
                for invalid_current in (False, True):
                    native = Native(folder / ("pn-invalid" if invalid_current else "pn-valid"), errors)
                    native.request("PN")
                    for _ in range(50):
                        if native.request("NET")[1] == "0": break
                        native.poll(100)
                    else: raise AssertionError("PN configuration not applied")
                    destination.stamp_cost = 3.25
                    native.request("RX " + announce(destination, 3.25).hex())
                    await_policy(native, destination, 2, 832)
                    private_ratchet = destination.ratchets[0]
                    selected = RNS.Identity._ratchet_public_bytes(private_ratchet)
                    native.request("CLEAR")
                    text = "PN invalid current key" if invalid_current else "PN prepared stamped envelope"
                    request = native.request("SEND " + destination.hash.hex() + " " + text.encode().hex())
                    native.poll(100)
                    if invalid_current:
                        selected = b"\x01" + bytes(31)  # signed, nonzero X25519 low-order input
                        with patch.object(RNS.Identity, "_ratchet_public_bytes", return_value=selected):
                            changed = announce(destination, 3.25)
                        native.request("RX " + changed.hex())
                        # The cost and seen_s stay identical; final dispatch must
                        # therefore reselect this new ratchet after async work.
                        native.poll(100)
                    outcomes = []
                    for _ in range(450):
                        _, reported = native.poll(100); outcomes += reported
                        tap = native.request("TAP")
                        if tap[1] != "0": break
                    else: raise AssertionError("worker did not reach prepared encoder")
                    assert tap[1:4] == ["1", "0" if invalid_current else "1", selected.hex()], tap
                    prepared, expected = bytes.fromhex(tap[4]), bytes.fromhex(tap[5])
                    message = LXMF.LXMessage.unpack_from_bytes(prepared)
                    assert message.signature_validated and message.hash == expected and len(message.stamp) == 32
                    if invalid_current:
                        assert tap[6:8] == ["-", "-"], tap
                        for _ in range(5):
                            _, reported = native.poll(100); outcomes += reported
                        assert native.request("TAP")[1] == "1", "failed ratchet retried base key"
                        assert any(value.startswith(request[2] + ":3:") for value in outcomes), outcomes
                    else:
                        encrypted = bytes.fromhex(tap[6])
                        assert RNS.Identity.full_hash(encrypted).hex() == tap[7]
                        assert recipient.decrypt(encrypted[16:]) is None
                        plain = recipient.decrypt(encrypted[16:], ratchets=[private_ratchet], enforce_ratchets=True)
                        assert encrypted[:16] == destination.hash and plain is not None
                        count = len(accepted)
                        assert router.lxmf_delivery(destination.hash + plain, RNS.Destination.SINGLE)
                        assert len(accepted) == count + 1 and accepted[-1].stamp_valid
                        assert accepted[-1].content.decode() == text
                    cases.append({"prepared_path": "invalid_current_ratchet" if invalid_current else "current_ratchet",
                        "tap": tap, "outcomes": outcomes, "base_fallback_calls": 0})
                    native.stop(); native = None
            store.close()
    finally:
        if native is not None:
            try: native.stop()
            except Exception:
                native.process.stdin.close()
                native.process.wait()
        errors.seek(0)
        diagnostics = errors.read().decode("utf-8", errors="replace")
        import sys as failure_state
        args.output.with_suffix(".partial.json").write_text(json.dumps({
            "scope": "Observed fixture progress only; final source/artifact/SDK postflight has not completed",
            "source_revision": revision, "source_manifest_sha256": manifest_before,
            "binary_sha256": binary_before, "oracle_sha256": oracle_before,
            "cases": cases, "enforcement": locals().get("enforcement", []),
            "native_runs": runs, "cleanup_native_exit": native.process.poll() if native is not None else None,
            "transcript": transcript, "stderr": diagnostics,
            "exception": repr(failure_state.exc_info()[1]) if failure_state.exc_info()[1] is not None else None
        }, indent=2) + "\n")
assert binary_before == hashlib.sha256(args.probe.read_bytes()).hexdigest()
assert source_hashes() == source_expected
assert manifest_before == hashlib.sha256(args.source_manifest.read_bytes()).hexdigest()
assert commands_before == hashlib.sha256(args.compile_commands.read_bytes()).hexdigest()
check_artifact(archive, True)
check_artifact(executable_binding, True)
check_artifact(executable_binding["map"], True)
assert revision == subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip()
assert oracle_before == {name: hashlib.sha256(Path(name).read_bytes()).hexdigest() for name in oracle_before}
assert not any(marker in diagnostics for marker in ("AddressSanitizer", "LeakSanitizer", "runtime error:")), diagnostics
result = {"scope": "actual Linux worker recipient postage through official Link and enforcing LXMF router, software radio only",
    "source_revision": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip(),
    "binary_sha256": binary_before, "oracle_sha256": oracle_before, "versions": versions,
    "source_manifest_sha256": manifest_before, "source_sha256": source_expected,
    "compile_commands_sha256": commands_before, "compile_closure": compile_closure,
    "runtime_archive": archive, "executable_binding": executable_binding,
    "runtime_handoff": source_manifest,
    "cases": cases, "enforcement": enforcement, "cold_recall": recalled, "native_runs": runs,
    "transcript": transcript, "stderr": diagnostics,
    "limits": "Tickets and ESP remain separate acceptance. PN validates actual worker -> prepared encryption plus official enforcing recipient, not full PN upload/store lifecycle."}
args.output.write_text(json.dumps(result, indent=2) + "\n")
print(json.dumps({"accepted_cases": len(cases), "runs": runs, "binary_sha256": binary_before}))
