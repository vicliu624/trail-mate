"""Headless LVGL 9.4 integration with the production runtime and generated pair."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import theme_bundle  # noqa: E402
import theme_firmware  # noqa: E402
import theme_assets  # noqa: E402
import theme_profiles  # noqa: E402


def write_factory_reference(root):
    """Make the original, uncompressed LVGL files independently of the FFat codec."""
    directory = root / "raw-factory"
    directory.mkdir(exist_ok=True)
    for key, name in enumerate(theme_assets.ASSET_NAMES, 1):
        w, h, pixels = theme_assets._source(name)
        (directory / f"{key}.bin").write_bytes(theme_assets._header(w, h) + pixels)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--signed", action="store_true")
    parser.add_argument("--lvgl-dir", type=Path, required=True)
    args = parser.parse_args()
    build = args.build.resolve()
    build.mkdir(parents=True, exist_ok=True)
    target = "tdeck"
    profile = theme_firmware.TARGETS[target]
    with tempfile.TemporaryDirectory() as temp:
        pair = Path(temp)
        key = public = None
        if args.signed:
            from cryptography.hazmat.primitives import serialization
            from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
            key = Ed25519PrivateKey.generate()
            public = pair / "release.pem"
            public.write_bytes(key.public_key().public_bytes(
                serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))
        theme_bundle._assemble(pair, profile, key)
        header = theme_firmware.build(pair, target, public)
        (build / "theme_pair.h").write_text(header, encoding="ascii")
        subprocess.run(["cmake", "-G", "Ninja", "-S", str(Path(__file__).resolve().parent),
                        "-B", str(build), f"-DLVGL_DIR={args.lvgl_dir.resolve()}"], check=True)
        subprocess.run(["cmake", "--build", str(build), "--parallel", "5",
                        "--target", "theme_integration"], check=True)
        root = pair / profile
        write_factory_reference(root)

        def start(case, directory=root):
            # Fresh process models a reboot. Only the generated card and FFat persist.
            subprocess.run([str(build / "theme_integration"), case], cwd=directory, check=True)

        if args.signed:
            start("flush-first")
            db = theme_bundle.card.Card(root / "sd", profile)
            assert db.serial == 0 and (db.index / "theme-state.a").read_bytes() == b"\0"
            start("default")
        start("select")
        start("late-card")
        if args.signed:
            start("flush-restore")
            db = theme_bundle.card.Card(root / "sd", profile)
            assert db.mode == 1 and db.phase == 0
            start("official")
            slots = {p.name: p.read_bytes() for p in db.index.glob("theme-state.*")}
            start("busy-layout")
            assert slots and slots == {p.name: p.read_bytes() for p in db.index.glob("theme-state.*")}
            start("official")
        start("choose-grid")
        start("grid")
        start("restore-list")
        start("remove")
        start("restore")
        start("default")
        start("select")
        versions = root / "sd" / theme_bundle.PACKS / "themes" / theme_bundle.TERM / "versions"
        asset, = versions.glob("*/assets/40.bin")
        original = asset.read_bytes()
        asset.write_bytes(original[:-1] + bytes([original[-1] ^ 1]))
        start("bad-term")
        asset.write_bytes(original)
        if args.signed:
            from offer_transactions import exercise_offers
            exercise_offers(pair / "offers", profile, key, public, start)
            independent_releases(root, profile, key, public, start)
            assert header == theme_firmware.build(pair, target, public)
        packed = root / "ffat" / theme_assets.FACTORY_THEME / "assets.bin"
        original = packed.read_bytes()
        for bad in (original[:-1], original[:-1] + bytes([original[-1] ^ 1])):
            packed.write_bytes(bad)
            start("bad-factory")
        packed.write_bytes(original)
        (root / "ffat" / theme_bundle.FACTORY / "factory-theme.header").write_bytes(b"TMFH")
        start("bad-factory")


def independent_releases(root, profile, key, public, start):
    """No compiler is invoked after these packages are created."""
    sd = root / "sd"
    packs = sd / theme_bundle.PACKS
    source = root / "independent.json"
    data = theme_profiles.source(profile, True)
    data["theme"] = "ridge.night"
    images = root / "custom-images"
    images.mkdir()
    blob = dict(theme_bundle._assets(True))["assets/1.bin"]
    (images / "1.bin").write_bytes(blob[:99] + bytes([blob[99] ^ 1]) + blob[100:])

    def pack(version, columns):
        data["version"] = version
        data["layouts"]["shell.dashboard"]["columns"] = columns
        source.write_text(json.dumps(data), encoding="utf-8")
        return theme_bundle.release.pack_source(source, profile, key, root, images)

    def apply(archive, operation):
        theme_bundle.verify_bundle(archive, profile, public, sd, operation=operation)

    official, = root.glob("trailmate.term-*.tmt")
    # One card carries packages for all nine targets, including identical
    # theme IDs/versions. Independently tamper with the local catalog too.
    db = theme_bundle.card.Card(sd, profile)
    local = db.index / "theme-index.a"
    original = local.read_bytes()
    for other in theme_bundle.PROFILES[1:]:
        payload, raw = theme_bundle.release.package(theme_bundle.files(other, True), other,
                                                   theme_bundle.TERM, theme_bundle.VERSION, key)
        theme_bundle.card.operate(sd, other, payload, raw, "install", theme_bundle.TERM, theme_bundle.VERSION)
        foreign = theme_bundle.card.Card(sd, other).rows[0]
        wrong = bytearray(foreign.raw[:252])
        wrong[168:170] = (1).to_bytes(2, "little")
        wrong[184:216] = theme_bundle.contract(profile)
        spoofed = theme_bundle.card.Record(foreign.identity, foreign.version, foreign.archive,
                                          theme_bundle.with_crc(wrong))
        local.write_bytes(theme_bundle.card.snapshot(8, [foreign, *db.rows, spoofed], 7))
        start("one-visible")
    local.write_bytes(theme_bundle.card.snapshot(8, [foreign, spoofed], 8))
    start("none-visible")
    local.write_bytes(original)
    start("one-visible")
    apply(official, "activate")
    start("official")
    first = pack("1.0.0", 1)
    apply(first, "install")
    start("official")
    before = theme_bundle.card.Card(sd, profile).serial
    start("browse")
    assert theme_bundle.card.Card(sd, profile).serial == before
    start("browse-apply")
    assert theme_bundle.card.Card(sd, profile).serial == before + 1
    start("custom")
    update = pack("1.1.0", 4)
    apply(update, "update")
    start("custom")
    apply(update, "activate")
    proof, = (packs / "themes/ridge.night/versions").glob("1.1.0-*/release.bin")
    good = proof.read_bytes()
    proof.write_bytes(good[:-1] + bytes([good[-1] ^ 1]))
    start("custom")
    assert theme_bundle.card.Card(sd, profile).code == 1
    proof.write_bytes(good)
    apply(update, "activate")
    start("updated")
    apply(first, "rollback")
    start("custom")
    db = theme_bundle.card.Card(sd, profile)
    slot = db.index / ("theme-index." + db.slot)
    full = slot.read_bytes()
    slot.write_bytes(full[:-1])
    start("custom")
    slot.write_bytes(full)
    apply(first, "uninstall")
    start("default")
    apply(update, "activate")
    start("updated")
    apply(first, "install")
    start("choose-older-release")
    start("custom")
    start("missing-receipts")
    assert theme_bundle.card.Card(sd, profile).mode == 0
    start("default")


if __name__ == "__main__":
    main()
