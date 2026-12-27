"""Boot all signed firmware profiles against the same removable volume."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

from check import theme_bundle as bundle, theme_firmware as firmware, theme_profiles, write_factory_reference


def run():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lvgl-dir", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    args = parser.parse_args()
    build = args.build.resolve()
    build.mkdir(exist_ok=True, parents=True)
    key = Ed25519PrivateKey.generate()
    with tempfile.TemporaryDirectory(dir=build) as temp:
        root = Path(temp)
        public = root / "test.pem"
        public.write_bytes(key.public_key().public_bytes(
            serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))
        sd = root / "sd"
        for profile in bundle.PROFILES:
            bundle._assemble(root, profile, key)
            archive, = (root / profile).glob("*.tmt")
            bundle.verify_bundle(archive, profile, public, sd)
        write_factory_reference(root)
        subprocess.run(["cmake", "-G", "Ninja", "-S", str(Path(__file__).resolve().parent),
                        "-B", str(build), f"-DLVGL_DIR={args.lvgl_dir.resolve()}"], check=True)
        seen = set()
        for target, profile in firmware.TARGETS.items():
            if profile in seen:
                continue
            seen.add(profile)
            (build / "theme_pair.h").write_text(firmware.build(root, target, public), encoding="ascii")
            subprocess.run(["cmake", "--build", str(build), "--target", "theme_integration",
                            "--parallel", "4"], check=True)
            executable = root / profile / "theme_integration"
            shutil.copy(build / "theme_integration", executable)
            factory = root / profile / "ffat"
            factory.rename(root / "ffat")
            for case in ("one-visible", "target-select", "target-restart"):
                subprocess.run([str(executable), case], cwd=root, check=True)
            (root / "ffat").rename(factory)
            for name in bundle.PROFILES:
                card = bundle.card.Card(sd, name)
                assert len(card.rows) == 1 and not card.phase
                assert card.current == (card.rows[0].reference if name in seen else bundle.card.ZERO)
            print(profile, "shared card passed", flush=True)
        assert seen == set(bundle.PROFILES)

        # Publish a new T-Deck release only after every firmware executable
        # has booted Term. Reuse those same binaries and the same SD volume.
        before = {name: bundle.card.Card(sd, name) for name in bundle.PROFILES}
        deck = firmware.TARGETS["tdeck"]
        source = root / "ridge.night.json"
        data = theme_profiles.source(deck, True)
        data.update(theme="ridge.night", version="1.0.0")
        data["layouts"]["shell.dashboard"]["columns"] = 1
        source.write_text(json.dumps(data), encoding="utf-8")
        archive = bundle.release.pack_source(source, deck, key, root)
        bundle.verify_bundle(archive, deck, public, sd)
        for name in bundle.PROFILES:
            factory = root / name / "ffat"
            factory.rename(root / "ffat")
            case = "browse" if name == deck else "target-restart"
            subprocess.run([str(root / name / "theme_integration"), case], cwd=root, check=True)
            (root / "ffat").rename(factory)
        for name, original in before.items():
            card = bundle.card.Card(sd, name)
            assert len(card.rows) == (2 if name == deck else 1)
            assert (card.serial, card.current, card.phase) == (original.serial, original.current, 0)
            assert card.generation == original.generation + (name == deck)
            print(name, "mixed card passed", len(card.rows), "visible", flush=True)


if __name__ == "__main__":
    run()
