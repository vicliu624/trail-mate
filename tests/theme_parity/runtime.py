"""Boot every signed profile against an independently packaged external source."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

from prepare import prepare, bundle, ROOT, Ed25519PrivateKey


def cycle(folder, exe, profile, archive, public, custom):
    with tempfile.TemporaryDirectory(dir=folder) as tmp:
        cwd = Path(tmp)
        shutil.copytree(folder / "ffat", cwd / "ffat")
        sd = cwd / "sd"
        bundle.verify_bundle(archive, profile, public, sd, operation="offer")

        def stage(case, offered, mode, phase=0):
            if case:
                subprocess.run([str(exe), "author-" + case], cwd=cwd, check=True)
            db = bundle.card.Card(sd, profile)
            row, = db.rows
            assert row.offered == offered and db.mode == mode and db.phase == phase
            assert db.current == (row.reference if mode else bundle.card.ZERO)
            assert (row.root(db) / "theme.tmb").is_file()

        stage(None, True, 0)
        stage("install", False, 1, 1)
        if custom:
            stage("custom", False, 2, 1)
        stage("grid" if custom else "active", False, 0)
        stage("remove", True, 0)
        bundle.verify_bundle(archive, profile, public, sd, operation="uninstall")
        assert not bundle.card.Card(sd, profile).rows
        print(profile, archive.name, "Extensions lifecycle passed", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lvgl-dir", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--author", nargs=2, type=Path, action="append", default=[],
                        metavar=("PROFILES", "IMAGES"), help="Custom profiles/<profile>/theme.json and images")
    args = parser.parse_args()
    build = args.build.resolve()
    build.mkdir(parents=True, exist_ok=True)
    keys = Ed25519PrivateKey.generate()
    with tempfile.TemporaryDirectory(dir=build) as td:
        root = Path(td) / "pair"
        prepare(root, keys)
        subprocess.run(["cmake", "-G", "Ninja", "-S", str(ROOT / "tests/theme_integration"),
                        "-B", str(build), f"-DLVGL_DIR={args.lvgl_dir.resolve()}"], check=True)
        counts = [0] * len(args.author)
        for profile in bundle.PROFILES:
            folder = root / profile
            public = root / "test.pem"
            shutil.copy(folder / "theme_pair.h", build / "theme_pair.h")
            subprocess.run(["cmake", "--build", str(build), "--target", "theme_integration",
                            "--parallel", "4"], check=True)
            exe = build / "theme_integration"
            subprocess.run([str(exe), "author-native"], cwd=folder, check=True)
            db = bundle.card.Card(folder / "sd", profile)
            assert not db.phase
            row, = [r for r in db.rows if r.reference == db.current]
            release = row.root(db)
            # A valid visual baseline must stop working if storage is damaged.
            for member in ("assets/18-7.bin", "theme.tmb"):
                target = release / member
                original = target.read_bytes()
                target.write_bytes(original[:-1])
                subprocess.run([str(exe), "author-broken"], cwd=folder, check=True)
                target.write_bytes(original)
                archive, = (folder / "releases").glob("*.tmt")
                bundle.verify_bundle(archive, profile, public, folder / "sd", operation="activate")
            cycle(folder, exe, profile, archive, public, False)
            if profile == "tdeck_full":
                # A native release must consume the author's colors as well
                # as preserve the reference pixels with the original palette.
                source = folder / "colors.json"
                data = json.loads((folder / "native.json").read_text(encoding="utf-8"))
                data["theme"] = "sample.pearl"
                data["palette"]["panel"] = "#D2F8E4"
                source.write_text(json.dumps(data), encoding="utf-8")
                colors = bundle.release.pack_source(source, profile, keys, folder / "colors")
                for operation in ("install", "activate"):
                    bundle.verify_bundle(colors, profile, public, folder / "sd", operation=operation)
                subprocess.run([str(exe), "author-palette"], cwd=folder, check=True)
            for i, (profiles, images) in enumerate(args.author):
                source = profiles / profile / "theme.json"
                if not source.is_file():
                    continue
                signed = bundle.release.pack_source(source, profile, keys, folder / f"author-{i}", images)
                cycle(folder, exe, profile, signed, public, True)
                counts[i] += 1
        if not all(counts):
            raise ValueError("No profile found in an author directory")
        print("Signed native profile count", len(bundle.PROFILES), "custom counts", counts)


if __name__ == "__main__":
    main()
