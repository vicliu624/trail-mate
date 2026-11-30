"""Pinned official SDK fixtures and acceptance checks for the shared owner.

This module performs no transport, worker, device or native executable action.
The native driver will call it only after the higher-priority ratchet handoff.
"""

import hashlib
import importlib.metadata
from pathlib import Path
from unittest.mock import patch

import LXMF
import RNS
from RNS.vendor import umsgpack


def require_pinned_oracle():
    expected = {"rns": "1.6.0", "lxmf": "1.3.0", "cryptography": "50.0.0"}
    for name, version in expected.items():
        assert importlib.metadata.version(name) == version, name
    return expected


def identity(seed):
    value = RNS.Identity(create_keys=False)
    assert value.load_private_key(bytes((seed + index) % 256 for index in range(64)))
    return value


def signed_fixture(name, content, title="Original signed title", fields=None):
    """Let the actual official packer choose the canonical field encodings."""
    local, remote = identity(17), identity(93)
    with patch.object(RNS.Transport, "register_destination", lambda destination: None):
        source = RNS.Destination(local, RNS.Destination.IN, RNS.Destination.SINGLE, "lxmf", "delivery")
        destination = RNS.Destination(remote, RNS.Destination.OUT, RNS.Destination.SINGLE, "lxmf", "delivery")
    message = LXMF.LXMessage(destination, source, content=content, title=title,
                            fields={0x7E: b"immutable field"} if fields is None else fields,
                            desired_method=LXMF.LXMessage.DIRECT)
    message.timestamp = 1700000000.25
    message.defer_stamp = True
    message.pack()
    RNS.Identity.remember(bytes(32), source.hash, local.get_public_key())
    RNS.Identity.remember(bytes(32), destination.hash, remote.get_public_key())
    raw = bytes(message.packed)
    assert raw[96] == 0x94
    assert hashlib.sha256(raw[:32] + raw[96:]).digest() == message.hash
    return {"name": name, "envelope_hex": raw.hex(), "message_hash_hex": message.hash.hex(),
            "source_hex": source.hash.hex(), "destination_hex": destination.hash.hex(),
            "source_public_hex": local.get_public_key().hex(), "timestamp": message.timestamp}


def fixtures():
    require_pinned_oracle()
    RNS.loglevel = RNS.LOG_ERROR
    return [signed_fixture("small", "Original signed message"),
            signed_fixture("multi_poll", "x" * 16384),
            signed_fixture("near_cap", "x" * 65000),
            signed_fixture("linux_cap", "x" * (3 * 1024 * 1024 - 148), title="", fields={})]


def verify_ready(fixture, prepared, kind, ticket=None, cost=0):
    """Verify native output using the official unpacker and stamp validator."""
    original = bytes.fromhex(fixture["envelope_hex"])
    expected_hash = bytes.fromhex(fixture["message_hash_hex"])
    assert prepared[:96] == original[:96], "Destination, source or signature changed"
    fields = umsgpack.unpackb(prepared[96:])
    original_fields = umsgpack.unpackb(original[96:])
    assert fields[:4] == original_fields
    assert umsgpack.packb(fields[:4]) == original[96:], "Signed field bytes changed"
    assert hashlib.sha256(prepared[:32] + umsgpack.packb(fields[:4])).digest() == expected_hash
    with patch.object(RNS.Reticulum, "get_instance") as get_instance:
        get_instance.return_value.is_blackholed.return_value = False
        parsed = LXMF.LXMessage.unpack_from_bytes(prepared, original_method=LXMF.LXMessage.DIRECT)
    assert parsed.signature_validated and parsed.hash == expected_hash
    assert parsed.timestamp == fixture["timestamp"]
    if kind == "none":
        assert len(fields) == 4 and prepared == original and parsed.stamp is None
    elif kind == "ticket":
        assert ticket is not None and len(ticket) == 16 and len(fields) == 5 and len(fields[4]) == 16
        assert fields[4] == RNS.Identity.truncated_hash(ticket + expected_hash)
        assert parsed.validate_stamp(100, tickets=[ticket])
    elif kind == "pow":
        assert len(fields) == 5 and len(fields[4]) == 32
        assert parsed.validate_stamp(cost)
    else:
        raise AssertionError(kind)
    return {"fixture": fixture["name"], "kind": kind, "envelope_bytes": len(prepared),
            "message_hash": expected_hash.hex(), "signature_valid": True,
            "first_four_bytes_unchanged": True, "stamp_bytes": len(fields[4]) if len(fields) == 5 else 0}


def oracle_source_hashes():
    paths = {"RNS/Identity.py": Path(RNS.__file__).with_name("Identity.py"),
             "RNS/Stamps.py": Path(RNS.__file__).with_name("Stamps.py"),
             "LXMF/LXMessage.py": Path(LXMF.__file__).with_name("LXMessage.py")}
    return {name: hashlib.sha256(path.read_bytes()).hexdigest() for name, path in paths.items()}
