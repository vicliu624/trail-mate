"""Exercise signed offer installation using the production C++ storage reader."""
import json

import theme_bundle as bundle
import theme_profiles as profiles


def exercise_offers(pair, profile, key, public, start):
    bundle._assemble(pair, profile, key)
    root = pair / profile
    sd = root / "sd"
    source = profiles.source(profile, False)
    source.update(theme="ridge.offer", version="1.0.0")
    path = root / "theme.json"
    path.write_text(json.dumps(source), encoding="utf-8")
    archive = bundle.release.pack_source(path, profile, key, root)
    bundle.verify_bundle(archive, profile, public, sd, operation="offer")
    initial = bundle.card.Card(sd, profile)
    reference = initial.rows[1].reference

    def run(case, offered, generation):
        start("offer-" + case, root)
        db = bundle.card.Card(sd, profile)
        assert db.rows[0] == initial.rows[0] and db.rows[1].reference == reference
        assert db.rows[1].offered == offered and db.generation == initial.generation + generation
        return db

    run("observe", True, 0)
    asset = initial.rows[1].root(initial) / "assets/18-7.bin"
    original = asset.read_bytes()
    asset.write_bytes(original[:-1] + bytes([original[-1] ^ 1]))
    run("corrupt", True, 0)
    asset.write_bytes(original)
    run("busy", True, 0)
    run("flush", True, 0)
    installed = run("install", False, 1)
    assert installed.mode == 0 and installed.serial == initial.serial
    assert run("activate", False, 1).phase == bundle.card.PENDING
    assert run("switch", False, 1).previous == reference
    assert run("previous", False, 1).previous == bytes(32)
    assert run("activate", False, 1).current == reference
    assert run("restore", False, 1).mode == 0
    run("flush-uninstall", False, 1)
    run("uninstall", True, 2)
    run("observe", True, 2)
    assert asset.read_bytes() == original
    bundle.verify_bundle(archive, profile, public, sd, operation="uninstall")
    assert not asset.exists()
