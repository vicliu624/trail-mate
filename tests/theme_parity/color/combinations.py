"""Cross input and presentation on signed settings choices in both boot slots."""
import argparse
import json
from pathlib import Path
import shutil
import tempfile

from interactions import ROOT, PROFILE, SCENARIOS
from pager_directories import PROFILES, capture
from prepare import Ed25519PrivateKey, bundle, prepare, theme_profiles

CHOICES = ("settings.option_detail", "settings.wifi_scan")
VIEWS = ("reference", "tiles", "list")


def prepare_combinations(media):
    key = Ed25519PrivateKey.generate()
    prepare(media, key)
    for profile in (PROFILE, *PROFILES):
        flows = theme_profiles.source(profile, True)["layouts"]
        for mode in range(3):
            for view in range(3):
                source = theme_profiles.source(profile, False)
                source.update(theme="fixture.choice", version="1.0.0", appearance="custom",
                              design={"launcher": {"panel": "none"}}, alternate={})
                for route in CHOICES:
                    names = SCENARIOS[route][2]
                    for slot, group in enumerate(("layouts", "alternate")):
                        page = dict(flows[route], interaction=names[(mode + slot) % 3],
                                    choice_layout=VIEWS[(view + slot) % 3], gap=slot * 8)
                        if slot:
                            page["children"] = page["children"][::-1]
                        source[group][route] = page
                directory = media / profile / "choices" / str(mode * 3 + view)
                directory.mkdir(parents=True)
                path = directory / "theme.json"
                path.write_text(json.dumps(source, indent=2), encoding="utf-8")
                bundle.release.pack_source(path, profile, key, directory)


def run_combinations(media, build, out):
    out.mkdir(parents=True)
    results = []
    starts = {}
    radio = {}
    for profile in (PROFILE, *PROFILES):
        folder = media / profile
        for i in range(9):
            directory = folder / "choices" / str(i)
            archive, = directory.glob("*.tmt")
            for slot, operation in enumerate(("activate", "activate-grid")):
                mode = (i // 3 + slot) % 3
                view = VIEWS[(i % 3 + slot) % 3]
                with tempfile.TemporaryDirectory() as tmp:
                    card = Path(tmp) / "sd"
                    for action in ("install", operation):
                        bundle.verify_bundle(archive, profile, media / "test.pem", card, operation=action)
                    shutil.copytree(ROOT / "tools/web_simulator/data/sd", card, dirs_exist_ok=True)
                    for name in CHOICES:
                        uid, page, modes = SCENARIOS[name]
                        devices = ("keys",) if profile == PROFILE else ("keys", "wheel")
                        for device in devices:
                            target = out / profile / name / str(slot) / modes[mode] / view / device
                            hashes = capture(build / profile, folder / "ffat", card, target, uid, page, device, mode)
                            if profile in PROFILES:
                                key = (slot, name, mode, view, device)
                                assert hashes == radio.setdefault(key, hashes), target
                            if device == "keys":
                                starts.setdefault((profile, name, slot, mode), set()).add(hashes[f"{uid}-start"])
                            results.append(dict(profile=profile, slot=slot, route=name, interaction=modes[mode],
                                                choice_layout=view, device=device, frames=hashes))
                            print(target.relative_to(out), "OK", flush=True)
    for key, frames in starts.items():
        assert len(frames) == 3, key
    (out / "combinations.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("prepare").add_argument("media", type=Path)
    run = commands.add_parser("run")
    for path in ("media", "build", "out"):
        run.add_argument(f"--{path}", type=Path, required=True)
    args = parser.parse_args()
    if args.command == "prepare":
        prepare_combinations(args.media.resolve())
    else:
        run_combinations(args.media.resolve(), args.build.resolve(), args.out.resolve())
