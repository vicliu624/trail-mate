"""Build test-only Linux media with a fresh in-memory key and no device access."""
import argparse
from pathlib import Path
import sys

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from scripts import theme_linux as linux


def prepare_linux(media: Path) -> None:
    if media.exists() and (not media.is_dir() or any(media.iterdir())):
        raise ValueError("Use an empty test directory")
    key = Ed25519PrivateKey.generate()
    public = key.public_key()
    pem = public.public_bytes(serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo)
    linux.bundle._write_tree(media, {"trusted.pem": pem})
    for profile in linux.TARGETS:
        destination = media / profile / "available"
        for source in sorted((ROOT / "themes").glob(f"*/*/linux/{profile}/theme.json")):
            path = linux.linux_pack(source, destination, key, profile)
            name = linux.linux_verify(path.read_bytes(), profile, public)
            if path.name != name:
                raise ValueError("Unexpected test package name")
            print(name, path.stat().st_size)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("media", type=Path)
    prepare_linux(parser.parse_args().media)
