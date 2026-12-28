"""Compare fresh native and signed-SD boots. The PNGs accompany raw RGB565 comparisons."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

REPO = Path(__file__).resolve().parents[3]
PHONE = "tdeck_pro_240x320_a7682e"
PCM = "tdeck_pro_240x320_pcm512a"
WATCH = "twatch_compact"
SIZES = {
    "tdeck_full": (320, 240), WATCH: (240, 240),
    "pager_compact_sx1262": (480, 222), "pager_compact_lr1121": (480, 222),
    PHONE: (240, 320), PCM: (240, 320), "tab5_touch": (1280, 720),
    "p4_tft_touch": (1168, 540), "p4_amoled_touch": (1232, 568),
}
ROUTES = {row["symbol"]: row["route"] for row in json.loads(
    (REPO / "themes/layouts/routes.json").read_text(encoding="utf-8"))}


def run_fixture(binary, args, pairs, frames, profile, name):
    outputs = {}
    for side in ("native", "external"):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            out = root / "captures"
            out.mkdir()
            shutil.copytree(pairs / profile / "ffat", root / "ffat")
            env = dict(os.environ, PARITY_OUTPUT=str(out), TRAIL_MATE_SETTINGS_ROOT=str(root / "settings"),
                       TRAIL_MATE_SD_ROOT=str(root / "sd"))
            env.pop("PARITY_SD", None)
            if side == "external":
                shutil.copytree(pairs / profile / "sd", root / "sd")
                env["PARITY_SD"] = "1"
            if name == "mono":
                shutil.copytree(REPO / "tools/web_simulator/data", root / "data")
            subprocess.run([str(binary), *map(str, args)], cwd=root, env=env, check=True)
            records = {}
            for path in sorted(out.glob("*.rgb565")):
                dest = frames / profile / name / side / path.name
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(path.with_suffix(".png"), dest.with_suffix(".png"))
                shutil.copyfile(path, dest)
                records[path.stem] = dest
            if not records:
                raise RuntimeError(f"No frames for {profile} {name} {side}")
            outputs[side] = records
    left, right = outputs["native"], outputs["external"]
    if left.keys() != right.keys():
        raise RuntimeError(f"Unpaired captures {left.keys() ^ right.keys()}")
    width, height = SIZES[profile]
    for token in left:
        symbol, state = token.split(".", 1)
        if name == "settings":
            state = "shared-" + state
        a, b = left[token].read_bytes(), right[token].read_bytes()
        if len(a) != len(b) or len(a) != 2 * width * height:
            raise RuntimeError(f"Invalid frame size {token}")
        diff = 0 if a == b else sum(x != y for x, y in zip(memoryview(a).cast("H"), memoryview(b).cast("H")))
        yield dict(profile=profile, route=ROUTES[symbol], state=state, width=width, height=height,
                   native_sha256=hashlib.sha256(a).hexdigest(), external_sha256=hashlib.sha256(b).hexdigest(),
                   diff_pixels=diff, fixture=name, native_png=str(left[token].with_suffix(".png").relative_to(frames)),
                   external_png=str(right[token].with_suffix(".png").relative_to(frames)))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--build", type=Path, required=True)
    p.add_argument("--pairs", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--only", nargs="+", help="Restrict to specified fixture names")
    args = p.parse_args()
    build = args.build.resolve()
    frames = args.out.resolve()
    frames.mkdir(parents=True, exist_ok=True)
    rows = []
    for profile, size in SIZES.items():
        fixtures = {"shell": (f"shell_{profile}", size)}
        if profile == WATCH:
            fixtures["watch"] = ("watch", ())
        if profile in (PHONE, PCM):
            fixtures["mono"] = (f"mono_{profile}", ())
            fixtures["settings"] = (f"settings_{profile}", ())
            fixtures["launcher"] = ("launcher" if profile == PHONE else "pcm_launcher", ())
        if profile == PHONE:
            fixtures["cellular"] = ("cellular", ())
        for name, (target, params) in fixtures.items():
            if args.only and name not in args.only:
                continue
            observed = list(run_fixture(build / target, params, args.pairs.resolve(), frames, profile, name))
            print(profile, name, len(observed), flush=True)
            rows.extend(observed)
    if not rows:
        raise RuntimeError("No observations")
    expected = [row for row in rows if row["state"] == "actual-identity"]
    for row in expected:
        row["notes"] = "Live identity and media availability change deliberately between absent SD and signed release."
    observations = [row for row in rows if row["state"] != "actual-identity"]
    keys = {(row["profile"], row["route"], row["state"]) for row in observations}
    if len(keys) != len(observations):
        raise RuntimeError("Duplicate profile, route and state")
    if any(not row["diff_pixels"] for row in expected):
        raise RuntimeError("The active identity did not change after inserting the signed library")
    for row in observations:
        if row["fixture"] == "mono" and row["state"] in ("installed", "active"):
            row["notes"] = "Controlled catalog metadata. Both processes render the same selected release, labels and actions."
    (frames / "compact.json").write_text(json.dumps(observations, indent=2) + "\n", encoding="utf-8")
    (frames / "identity.json").write_text(json.dumps(expected, indent=2) + "\n", encoding="utf-8")
    changed = [row for row in observations if row["diff_pixels"]]
    if changed:
        raise RuntimeError(f"Unexpected differences: {changed}")


if __name__ == "__main__":
    main()
