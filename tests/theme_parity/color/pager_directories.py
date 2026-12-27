"""Verify keyboard and wheel input on both Pager radios using identical palettes."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

from interactions import ROOT, SCENARIOS
from prepare import Ed25519PrivateKey, bundle, prepare, theme_profiles

PROFILES = ("pager_compact_lr1121", "pager_compact_sx1262")
KEY_FRAMES = {2: 6, 3: 16, 4: 6, 5: 8, 6: 11, 7: 10, 46: 8, 39: 16, 40: 16, 48: 7, 49: 7, 50: 6,
              42: 17, 43: 8, 44: 11, 83: 12, 45: 6, 53: 8, 54: 7, 8: 12, 9: 5,
              51: 12, 73: 8, 76: 12, 75: 8, 77: 8, 78: 12}
DIRECTORIES = {name: data for name, data in SCENARIOS.items() if data[0] in KEY_FRAMES}


def provision(media):
    key = Ed25519PrivateKey.generate()
    prepare(media, key)
    for profile in PROFILES:
        folder = media / profile / "directories"
        folder.mkdir()
        layouts = theme_profiles.source(profile, True)["layouts"]
        for variant in range(3):
            theme = theme_profiles.source(profile, False)
            theme.update(theme=f"fixture.directories{variant}", version="1.0.0",
                         appearance="custom", design={"launcher": {"panel": "none"}})
            # Rotate interactions across packages without changing any visual tokens.
            for name, (_, _, modes) in DIRECTORIES.items():
                for slot, field in enumerate(("layouts", "alternate")):
                    theme[field][name] = dict(layouts[name], interaction=modes[(variant + slot) % 3])
            path = folder / f"{variant}.json"
            path.write_text(json.dumps(theme, indent=2), encoding="utf-8")
            bundle.release.pack_source(path, profile, key, folder / str(variant))


def capture(binary, flash, card, target, uid, page, device, mode):
    target.mkdir(parents=True)
    command = "probe" if device == "keys" else "wheel"
    with tempfile.TemporaryDirectory() as work:
        cwd = Path(work)
        (cwd / "data").symlink_to(ROOT / "tools/web_simulator/data", target_is_directory=True)
        shutil.copytree(flash, cwd / "ffat")
        shutil.copytree(card, cwd / "sd")
        with (target / "events.log").open("wb") as log:
            subprocess.run([binary, "design", str(page), target, str(uid), f"{command}-{mode + 1}"],
                           cwd=cwd, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=40)
    hashes = {p.stem: hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(target.glob("*.png"))}
    if device == "keys":
        expected = KEY_FRAMES[uid] + (mode if uid in (5, 46) else 0)
        if uid == 4 and binary.name == "tdeck_full":
            expected -= 1  # The T-Deck already opens in reading mode.
        assert len(hashes) == expected, (target, list(hashes))
        assert hashes[f"{uid}-start"] != hashes[f"{uid}-move"], target
    else:
        steps = {"entry", "wheel", "restore"}
        if uid == 4:
            steps.update(("read", "older", "newer"))
        if uid in (42, 43):
            steps.update(("press", "escape", "cancelled", "directory"))
        if uid == 42:
            steps.add("info")
        assert hashes.keys() == {f"{uid}-{step}" for step in steps}, (target, list(hashes))
        assert hashes[f"{uid}-entry"] != hashes[f"{uid}-wheel"], target
    return hashes


def exercise(media, build, out):
    out.mkdir(parents=True)
    results = []
    frames = {}
    for profile in PROFILES:
        folder = media / profile
        for variant in range(3):
            archive, = (folder / "directories" / str(variant)).glob("*.tmt")
            for slot, operation in enumerate(("activate", "activate-grid")):
                mode = (variant + slot) % 3
                with tempfile.TemporaryDirectory() as work:
                    card = Path(work) / "sd"
                    for action in ("install", operation):
                        bundle.verify_bundle(archive, profile, media / "test.pem", card, operation=action)
                    shutil.copytree(ROOT / "tools/web_simulator/data/sd", card, dirs_exist_ok=True)
                    for route, (uid, page, names) in DIRECTORIES.items():
                        for device in ("keys", "wheel"):
                            target = out / profile / route / names[mode] / str(slot) / device
                            hashes = capture(build / profile, folder / "ffat", card, target, uid, page, device, mode)
                            # The same mode must render identically across both radios, slots and packages.
                            reference = frames.setdefault((route, mode, device), hashes)
                            assert hashes == reference, target
                            results.append(dict(profile=profile, route=route, interaction=names[mode],
                                                slot=slot, package=archive.name, device=device, frames=hashes))
                print(profile, archive.name, operation, "OK", flush=True)
    for route, (uid, _, _) in DIRECTORIES.items():
        first = "catalog" if uid == 7 else "start"
        starts = [frames[route, mode, "keys"][f"{uid}-{first}"] for mode in range(3)]
        assert len(set(starts)) == 3, route
        for mode in range(3):
            if uid != 7:
                assert frames[route, mode, "wheel"][f"{uid}-entry"] == starts[mode], (route, mode)
            else:
                # The keyboard navigates to an option first. The wheel starts
                # inside the category selector with no prior row movement.
                assert frames[route, mode, "wheel"]["7-entry"] != frames[route, mode, "keys"]["7-start"]
    assert len(results) == len(PROFILES) * 3 * 2 * len(KEY_FRAMES) * 2
    (out / "pager_directories.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    print(len(results), "Pager input sequences passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("prepare").add_argument("media", type=Path)
    run = commands.add_parser("run")
    for field in ("media", "build", "out"):
        run.add_argument(f"--{field}", type=Path, required=True)
    args = parser.parse_args()
    if args.command == "prepare":
        provision(args.media.resolve())
    else:
        exercise(args.media.resolve(), args.build.resolve(), args.out.resolve())
