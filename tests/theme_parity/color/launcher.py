"""Build signed, throwaway launchers and exercise the T-Deck LVGL input devices."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests/theme_parity"))
from prepare import Ed25519PrivateKey, bundle, prepare, theme_profiles

PROFILE = "tdeck_full"
ROUTE = "shell.dashboard"
CASES = {
    "rail": ("rail", 3, 1, 6),
    "list": ("list", 1, 4, 0),
    "pages": ("pages", 3, 2, 4),
    "short": ("pages", 4, 2, 5),
}


def sign_launchers(media, key):
    folder = media / PROFILE / "launcher"
    folder.mkdir()
    grid = theme_profiles.source(PROFILE, True)["layouts"][ROUTE]
    for name, (mode, columns, rows, gap) in CASES.items():
        source = theme_profiles.source(PROFILE, False)
        source.update(theme=f"fixture.{name}", version="1.0.0", appearance="custom")
        source["design"] = {"launcher": {"panel": "none", "dashboard": "hide", "meter": True}}
        # Test both slots with primary and alternate layouts that differ.
        layout = dict(grid, type=mode, columns=columns, rows=rows, gap=gap)
        source["layouts"][ROUTE] = grid if mode == "list" else layout
        source["alternate"][ROUTE] = layout if mode == "list" else grid
        path = folder / f"{name}.json"
        path.write_text(json.dumps(source, indent=2), encoding="utf-8")
        bundle.release.pack_source(path, PROFILE, key, folder / name)


def run_launchers(media, build, out):
    profile = media / PROFILE
    frames = {}
    for name, (mode, columns, rows, gap) in CASES.items():
        archive, = (profile / "launcher" / name).glob("*.tmt")
        folder = out / name
        folder.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=folder) as tmp:
            cwd = Path(tmp)
            (cwd / "data").symlink_to(ROOT / "tools/web_simulator/data", target_is_directory=True)
            shutil.copytree(profile / "ffat", cwd / "ffat")
            operation = "activate-grid" if mode == "list" else "activate"
            for action in ("install", operation):
                bundle.verify_bundle(archive, PROFILE, media / "test.pem", cwd / "sd", operation=action)
            with (folder / "events.log").open("wb") as log:
                subprocess.run([build / PROFILE, "design", "10", folder, "1", f"input-{mode}"],
                               cwd=cwd, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=40)
        images = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(folder.glob("*.png"))}
        assert len(images) == 9 and images["01-start.png"] != images["02-next.png"]
        assert images["02-next.png"] != images["05-pressed.png"]
        frames[name] = {"archive": archive.name, "operation": operation, "layout": mode,
                        "columns": columns, "rows": rows, "gap": gap, "png_sha256": images}
        print(name, "passed", len(images), "frames")
    (out / "launcher.json").write_text(json.dumps(frames, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("prepare").add_argument("media", type=Path)
    run = commands.add_parser("run")
    for name in ("media", "build", "out"):
        run.add_argument(f"--{name}", required=True, type=Path)
    args = parser.parse_args()
    media = args.media.resolve()
    if args.command == "prepare":
        key = Ed25519PrivateKey.generate()
        prepare(media, key)
        sign_launchers(media, key)
    else:
        run_launchers(media, args.build.resolve(), args.out.resolve())
