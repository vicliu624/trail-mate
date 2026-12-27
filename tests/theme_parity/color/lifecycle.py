"""Tap the T-Deck Extensions controls across three fresh process launches."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "scripts"))
import theme_bundle as bundle


def lifecycle(build, media, out):
    profile = "tdeck_full"
    source = media / profile
    out.mkdir(parents=True, exist_ok=True)
    archive, = (source / "releases").glob("*.tmt")
    results = []
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        cwd = Path(tmp)
        shutil.copytree(source / "ffat", cwd / "ffat")
        (cwd / "data").symlink_to(ROOT / "tools/web_simulator/data", target_is_directory=True)
        sd = cwd / "sd"
        bundle.verify_bundle(archive, profile, media / "test.pem", sd, operation="offer")
        original = bundle.card.Card(sd, profile)
        item, = original.rows
        assert item.offered and original.mode == 0 and original.phase == bundle.card.COMMITTED
        release = item.root(original)
        files = {path: path.read_bytes() for path in release.rglob("*") if path.is_file()}
        assert files and release / "theme.tmb" in files

        for stage, offered, mode, phase in (("install", False, 1, bundle.card.PENDING),
                                             ("restore", False, 0, bundle.card.COMMITTED),
                                             ("remove", True, 0, bundle.card.COMMITTED)):
            with (out / f"{stage}.log").open("wb") as log:
                subprocess.run([build / profile, "lifecycle", stage, out], cwd=cwd, stdout=log,
                               stderr=subprocess.STDOUT, check=True, timeout=40)
            card = bundle.card.Card(sd, profile)
            row, = card.rows
            assert row.reference == item.reference and row.offered == offered
            assert card.mode == mode and card.phase == phase
            assert card.current == (row.reference if mode else bundle.card.ZERO)
            assert all(path.read_bytes() == data for path, data in files.items())
            results.append({"stage": stage, "offered": row.offered, "mode": mode, "phase": phase,
                            "release_files_verified": len(files)})
    frames = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(out.glob("[0-9][0-9]-*.png"))}
    assert len(frames) == 13
    report = {"profile": profile, "archive": archive.name, "processes": results, "png_sha256": frames}
    (out / "lifecycle.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"{len(frames)} frames, {len(results)} process launches, all release files preserved")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--media", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    lifecycle(args.build.resolve(), args.media.resolve(), args.out.resolve())
