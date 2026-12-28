"""Exercise one signed route at a time with native siblings on T-Deck."""
import argparse
import json
from pathlib import Path
import shutil
import tempfile

from interactions import PROFILE, SCENARIOS, ROOT
from pager_directories import capture
from prepare import Ed25519PrivateKey, bundle, prepare, theme_profiles


# Test both directions. A custom review must work on a native preview and
# a custom browser alone must preserve the original next-boot selection.
SINGLE = ("themes.activate", "themes.preview", "themes.revert_builtin",
          "protocol_probe.overview", "protocol_probe.detail",
          "settings.option_detail", "settings.wifi_scan",
          "input.secret", "settings.editor", "settings.wifi_connect",
          "usb_storage.status", "walkie.status", "sstv.status")


def prepare_single(media):
    key = Ed25519PrivateKey.generate()
    prepare(media, key)
    flows = theme_profiles.source(PROFILE, True)["layouts"]
    for route in SINGLE:
        for mode in SCENARIOS[route][2]:
            source = theme_profiles.source(PROFILE, False)
            source.update(theme="fixture.single", version="1.0.0", appearance="custom",
                          design={"launcher": {"panel": "none"}})
            source["layouts"][route] = dict(flows[route], interaction=mode)
            source["alternate"] = {}
            directory = media / PROFILE / route / mode
            directory.mkdir(parents=True)
            path = directory / "theme.json"
            path.write_text(json.dumps(source, indent=2), encoding="utf-8")
            bundle.release.pack_source(path, PROFILE, key, directory)


def run_single(media, build, out):
    folder = media / PROFILE
    out.mkdir(parents=True)
    results = []
    for route in SINGLE:
        uid, page, modes = SCENARIOS[route]
        starts = set()
        for index, mode in enumerate(modes):
            archive, = (folder / route / mode).glob("*.tmt")
            with tempfile.TemporaryDirectory() as tmp:
                card = Path(tmp) / "sd"
                for action in ("install", "activate"):
                    bundle.verify_bundle(archive, PROFILE, media / "test.pem", card, operation=action)
                shutil.copytree(ROOT / "tools/web_simulator/data/sd", card, dirs_exist_ok=True)
                hashes = capture(build / PROFILE, folder / "ffat", card, out / route / mode,
                                 uid, page, "keys", index)
            starts.add(hashes[f"{uid}-start"])
            results.append(dict(route=route, interaction=mode, frames=hashes))
            print(route, mode, "passed", flush=True)
        assert len(starts) == len(modes), route
    (out / "isolated.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("prepare").add_argument("media", type=Path)
    run = commands.add_parser("run")
    for path in ("media", "build", "out"):
        run.add_argument(f"--{path}", type=Path, required=True)
    args = parser.parse_args()
    if args.command == "prepare":
        prepare_single(args.media.resolve())
    else:
        run_single(args.media.resolve(), args.build.resolve(), args.out.resolve())
