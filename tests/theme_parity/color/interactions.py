"""Drive production views from locally signed packages with identical colors."""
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
# Route, simulator page, required interactions in wire order.
SCENARIOS = {
    "chat.compose": (5, 7, ("focus", "review", "commands")),
    "team.compose": (46, 7, ("focus", "review", "commands")),
    "input.ime": (39, 7, ("inline", "palette", "shortcuts")),
    "input.candidates": (40, 7, ("ribbon", "matrix", "numbered")),
    "map.route_detail": (48, 15, ("inline", "atlas", "layers")),
    "gps.status": (49, 15, ("inspect", "instruments", "console")),
    "tracker.status": (51, 14, ("inspect", "shelf", "commands")),
    "calculator.main": (73, 0, ("preview", "banks", "recall")),
    "agenda.list": (76, 21, ("day", "week", "timeline")),
    "node_info.summary": (75, 12, ("inspect", "pages", "numbered")),
    "music.player": (77, 19, ("transport", "shelf", "jump")),
    "geocaching.list": (78, 20, ("inspect", "pages", "commands")),
    "gps.sky_plot": (50, 1, ("inspect", "scope", "signals")),
    "map.workspace": (2, 15, ("floating", "palette", "rail")),
    "chat.inbox": (3, 5, ("preview", "tiles", "ledger")),
    "chat.conversation": (4, 6, ("thread", "cards", "log")),
    "settings.option_list": (6, 11, ("inspect", "tiles", "ledger")),
    "settings.filters": (7, 11, ("switcher", "tabs", "commands")),
    "contacts.list": (42, 12, ("preview", "tiles", "ledger")),
    "contacts.detail": (43, 12, ("inspect", "pages", "commands")),
    "team.status": (44, 13, ("preview", "tiles", "ledger")),
    "team.members": (83, 13, ("preview", "tiles", "ledger")),
    "team.member_detail": (45, 13, ("inspect", "pages", "commands")),
    "network.status": (53, 9, ("preview", "tiles", "ledger")),
    "network.detail": (54, 9, ("reading", "pages", "commands")),
    "extensions.list": (8, 8, ("preview", "tiles", "ledger")),
    "extensions.detail": (9, 8, ("inspect", "pages", "commands")),
    "themes.activate": (10, 8, ("inspect", "pages", "numbered")),
    "protocol_probe.overview": (55, 16, ("inspect", "pages", "numbered")),
    "protocol_probe.detail": (56, 16, ("inspect", "pages", "numbered")),
    "settings.option_detail": (58, 11, ("inspect", "pages", "numbered")),
    "settings.wifi_scan": (60, 11, ("inspect", "pages", "numbered")),
    "themes.preview": (67, 8, ("inspect", "pages", "numbered")),
    "themes.revert_builtin": (68, 8, ("inspect", "pages", "numbered")),
    "input.secret": (41, 11, ("inline", "review", "commands")),
    "settings.editor": (59, 11, ("inline", "review", "commands")),
    "settings.wifi_connect": (61, 11, ("inline", "review", "commands")),
    "usb_storage.status": (69, 2, ("inspect", "pages", "numbered")),
    "walkie.status": (71, 3, ("inspect", "pages", "numbered")),
    "sstv.status": (72, 4, ("inspect", "pages", "numbered")),
}


def provision(media):
    key = Ed25519PrivateKey.generate()
    prepare(media, key)
    folder = media / PROFILE / "interactions"
    folder.mkdir()
    for variant in range(3):
        theme = theme_profiles.source(PROFILE, False)
        # The dashboard, palette, fonts and art are deliberately identical.
        theme.update(theme=f"fixture.pages{variant}", version="1.0.0", appearance="custom",
                     design={"launcher": {"panel": "none"}})
        flows = theme_profiles.source(PROFILE, True)["layouts"]
        for route, (_, _, names) in SCENARIOS.items():
            theme["layouts"][route] = dict(flows[route], interaction=names[variant])
            theme["alternate"][route] = dict(flows[route], interaction=names[(variant + 1) % 3])
        path = folder / f"{variant}.json"
        path.write_text(json.dumps(theme, indent=2), encoding="utf-8")
        bundle.release.pack_source(path, PROFILE, key, folder / str(variant))
        # These pages render the release name and boot slot. Use one visible
        # identity on separate disposable cards to isolate mode differences.
        choice = folder / f"choice{variant}.json"
        choice.write_text(json.dumps(dict(theme, theme="fixture.choice")), encoding="utf-8")
        bundle.release.pack_source(choice, PROFILE, key, folder / f"choice{variant}")
        # Rotate the category control in isolation. The option list and all
        # other pages remain native in these independent packages.
        selector = "settings.filters"
        for field in ("layouts", "alternate"):
            theme[field] = {name: (value if name == selector else "native")
                            for name, value in theme[field].items()}
        theme["theme"] = f"fixture.filters{variant}"
        path = folder / f"filters{variant}.json"
        path.write_text(json.dumps(theme, indent=2), encoding="utf-8")
        bundle.release.pack_source(path, PROFILE, key, folder / f"filters{variant}")


def exercise(media, build, out):
    profile = media / PROFILE
    results = []
    frames = {}
    scenarios = dict(SCENARIOS)
    scenarios["settings.filters-only"] = SCENARIOS["settings.filters"]
    for variant in range(3):
        for slot, operation in enumerate(("activate", "activate-grid")):
            mode = (variant + slot) % 3
            for route, (uid, page, names) in scenarios.items():
                folder = f"filters{variant}" if route == "settings.filters-only" else str(variant)
                if route.startswith("themes."):
                    folder = f"choice{variant}"
                archive, = (profile / "interactions" / folder).glob("*.tmt")
                target = out / route / names[mode] / str(slot)
                target.mkdir(parents=True)
                with tempfile.TemporaryDirectory(dir=target) as work:
                    cwd = Path(work)
                    (cwd / "data").symlink_to(ROOT / "tools/web_simulator/data", target_is_directory=True)
                    shutil.copytree(profile / "ffat", cwd / "ffat")
                    for action in ("install", operation):
                        bundle.verify_bundle(archive, PROFILE, media / "test.pem", cwd / "sd", operation=action)
                    shutil.copytree(cwd / "data/sd", cwd / "sd", dirs_exist_ok=True)
                    with (target / "events.log").open("wb") as log:
                        subprocess.run([build / PROFILE, "design", str(page), target, str(uid), f"probe-{mode + 1}"],
                                       cwd=cwd, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=40)
                hashes = {p.stem: hashlib.sha256(p.read_bytes()).hexdigest() for p in target.glob("*.png")}
                expected = {5: 8 + mode, 46: 8 + mode, 39: 16, 40: 16, 48: 7, 49: 7,
                            3: 16, 4: 5, 6: 11, 7: 10, 8: 12, 9: 5, 42: 17, 43: 8,
                            44: 11, 45: 6, 83: 12, 53: 8, 54: 7, 51: 12, 73: 8, 76: 12,
                            75: 8, 77: 8, 78: 12, 10: 8, 55: 8, 56: 8, 58: 11, 60: 8, 67: 8, 68: 8,
                            41: 8, 59: 8, 61: 8, 69: 8, 71: 8, 72: 8}
                assert len(hashes) == expected.get(uid, 6), (uid, mode, list(hashes))
                assert hashes[f"{uid}-move"] != hashes[f"{uid}-start"]
                # A/B is intentionally visible on the chooser. Compare the
                # three styles within each slot, keeping the label constant.
                group = slot if route.startswith("themes.") else 0
                fingerprint = frames.setdefault((route, mode, group), hashes)
                assert fingerprint == hashes, (route, names[mode], operation)
                results.append(dict(route=route, interaction=names[mode], slot=slot, package=archive.name,
                                    frames=hashes))
                print(route, names[mode], operation, "OK", flush=True)
    for name, (uid, _, _) in scenarios.items():
        first = "catalog" if uid == 7 else "start"
        for group in (0, 1) if name.startswith("themes.") else (0,):
            assert len({frames[name, i, group][f"{uid}-{first}"] for i in range(3)}) == 3, name
    assert len({frames["settings.filters-only", i, 0]["7-start"] for i in range(3)}) == 1
    (out / "interactions.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")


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
