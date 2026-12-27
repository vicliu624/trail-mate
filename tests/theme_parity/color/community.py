"""Replay the signed, independently authored examples using each slot's actual choices."""
import argparse
import json
from pathlib import Path
import shutil
import tempfile

from interactions import ROOT, PROFILE, SCENARIOS
from pager_directories import PROFILES, capture
from prepare import Ed25519PrivateKey, bundle, prepare

# Limit hardware here to simulators with input probes. Static image and
# package lifecycle checks cover the other supported targets separately.
TARGETS = (PROFILE, *PROFILES)
PROJECTS = ROOT / "themes/community"


def sign_projects(media):
    key = Ed25519PrivateKey.generate()
    prepare(media, key)
    for profile in TARGETS:
        for source in sorted(PROJECTS.glob(f"*/profiles/{profile}/theme.json")):
            project = source.parents[2]
            folder = media / profile / "community" / project.name
            bundle.release.pack_source(source, profile, key, folder, images=project / "images")
            shutil.copyfile(source, folder / "source.json")


def project_modes(source, slot):
    # Explicit alternate pages replace the entire primary page. Omitted
    # pages inherit, including their interaction. Never infer it from the ID.
    pages = dict(source["layouts"])
    if slot:
        pages.update(source["alternate"])
    for route, (uid, page, options) in SCENARIOS.items():
        layout = pages.get(route)
        if isinstance(layout, dict) and "interaction" in layout:
            name = layout["interaction"]
            yield route, uid, page, name, options.index(name)


def exercise_projects(media, build, out, profiles):
    out.mkdir(parents=True)
    results = []
    pager_frames = {}
    for profile in profiles:
        folder = media / profile
        projects = sorted((folder / "community").glob("*/source.json"))
        if not projects:
            raise ValueError(f"No projects for {profile}")
        for path in projects:
            source = json.loads(path.read_text(encoding="utf-8"))
            archive, = path.parent.glob("*.tmt")
            identity = source["theme"]
            assert path.parent.name == identity and profile == source["profile"]
            for slot, operation in enumerate(("activate", "activate-grid")):
                with tempfile.TemporaryDirectory() as work:
                    card = Path(work) / "sd"
                    for action in ("install", operation):
                        bundle.verify_bundle(archive, profile, media / "test.pem", card, operation=action)
                    db = bundle.card.Card(card, profile)
                    active, = (row for row in db.rows if row.reference == db.current)
                    assert (active.identity, active.version, db.mode) == (identity, source["version"], slot + 1)
                    shutil.copytree(ROOT / "tools/web_simulator/data/sd", card, dirs_exist_ok=True)
                    modes = list(project_modes(source, slot))
                    if not modes:
                        raise ValueError(f"No interactive pages in {archive.name} slot {slot}")
                    for route, uid, page, name, mode in modes:
                        for device in (("keys",) if profile == PROFILE else ("keys", "wheel")):
                            dest = out / profile / identity / str(slot) / route / device
                            hashes = capture(build / profile, folder / "ffat", card, dest, uid, page, device, mode)
                            if profile in PROFILES:
                                key = (identity, slot, route, device, name)
                                assert hashes == pager_frames.setdefault(key, hashes), dest
                            results.append(dict(profile=profile, package=archive.name, slot=slot, route=route,
                                                interaction=name, device=device, frames=hashes))
                print(profile, archive.name, operation, len(modes), "routes", flush=True)
    (out / "projects.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    print(len(results), "authored input sequences passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("prepare").add_argument("media", type=Path)
    run = commands.add_parser("run")
    for field in ("media", "build", "out"):
        run.add_argument(f"--{field}", type=Path, required=True)
    run.add_argument("--profiles", nargs="+", choices=TARGETS, default=TARGETS)
    args = parser.parse_args()
    if args.command == "prepare":
        sign_projects(args.media.resolve())
    else:
        exercise_projects(args.media.resolve(), args.build.resolve(), args.out.resolve(), args.profiles)


if __name__ == "__main__":
    main()
