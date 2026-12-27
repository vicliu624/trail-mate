"""Prepare signed external author packs after generating firmware trust headers."""
import argparse
import json
from pathlib import Path
import sys

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/theme_integration"))
from check import theme_bundle as bundle, theme_profiles, theme_firmware, write_factory_reference


def prepare(root, key=None):
    root.mkdir(exist_ok=False, parents=True)
    key = key or Ed25519PrivateKey.generate()
    public = root / "test.pem"
    public.write_bytes(key.public_key().public_bytes(
        serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))
    for profile in bundle.PROFILES:
        target = next(t for t, p in theme_firmware.TARGETS.items() if p == profile)
        folder = root / profile
        bundle._assemble(root, profile, key)
        header = theme_firmware.build(root, target, public)
        (folder / "theme_pair.h").write_text(header, encoding="ascii")
        data = theme_profiles.source(profile, False)
        data.update(theme="author.mirror", version="1.0.0", appearance="native")
        source = folder / "native.json"
        source.write_text(json.dumps(data, indent=2), encoding="utf-8")
        archive = bundle.release.pack_source(source, profile, key, folder / "releases")
        sd = folder / "sd"
        for operation in ("install", "activate"):
            bundle.verify_bundle(archive, profile, public, sd, operation=operation)
        card = bundle.card.Card(sd, profile)
        row, = [r for r in card.rows if r.reference == card.current]
        assert row.identity == data["theme"] and row.version == data["version"]
        assert header == theme_firmware.build(root, target, public)
        (folder / "native.tmb").write_bytes((row.root(card) / "theme.tmb").read_bytes())
        write_factory_reference(folder)
        print(profile, row.identity, row.version, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="New, empty output path for disposable fixtures")
    prepare(parser.parse_args().directory.resolve())
