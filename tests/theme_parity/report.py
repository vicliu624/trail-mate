"""Audit the saved PNGs against the original frame hashes and SDK route inventory."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import shutil
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import theme_layout
import theme_profiles


def load(path):
    return json.loads(path.read_text(encoding="utf-8"))


def frame(path, row, mode):
    with Image.open(path) as image:
        assert image.size == (row["width"], row["height"]), path
        rgb = np.asarray(image.convert("RGB"), dtype=np.uint16)
    if row["profile"].startswith("tdeck_pro_"):
        raw = np.fromfile(path.with_suffix(".rgb565"), dtype="<u2").reshape(rgb.shape[:2])
        level = (raw >> 11) * 299 + ((raw >> 5) & 63) * 587 + (raw & 31) * 114
        assert np.all(rgb == ((level >= 16384) * 255)[:, :, None]), path
    else:
        raw = ((rgb[:, :, 0] >> 3) << 11) | ((rgb[:, :, 1] >> 2) << 5) | (rgb[:, :, 2] >> 3)
    digest = hashlib.sha256(raw.astype("<u2").tobytes()).hexdigest()
    assert digest == row[f"{mode}_sha256"], (path, digest, row[f"{mode}_sha256"])
    return raw


def audit(color, compact, out):
    assert not load(color / "errors.json")
    data = []
    images = out / "frames"
    images.mkdir(parents=True, exist_ok=True)
    for folder, filename in ((color, "observations.json"), (compact, "compact.json"), (compact, "identity.json")):
        for row in load(folder / filename):
            frames = []
            for mode in ("native", "external"):
                key = mode + "_png"
                name = row[key] if key in row else row["path"] + f"/{mode}.png"
                origin = folder / name
                frames.append(frame(origin, row, mode))
                dest = images / (row[f"{mode}_sha256"] + ".png")
                if not dest.exists() or dest.read_bytes() != origin.read_bytes():
                    shutil.copyfile(origin, dest)
                row[key] = dest.relative_to(out).as_posix()
            changed = frames[0] != frames[1]
            assert int(changed.sum()) == row["diff_pixels"]
            if filename == "identity.json":
                assert row["route"] == "mono.extensions" and row["state"] == "actual-identity"
            elif row["diff_pixels"]:
                assert row.get("same_title_sha256") and row["diff_outside_active_label"] == 0
                x1, y1, x2, y2 = row["active_label"]
                changed[y1:y2+1, x1:x2+1] = False
                assert not changed.any()
            data.append(row)
    keys = {(r["profile"], r["route"], r["state"], r["fixture"]) for r in data}
    assert len(keys) == len(data)
    assert {r["profile"] for r in data} == set(theme_profiles.PROFILES)
    inventory = {}
    for i, profile in enumerate(theme_profiles.PROFILES, 1):
        required = {r["route"] for r in theme_layout.registry(i)}
        cases = [r for r in data if r["profile"] == profile]
        seen = {r["route"] for r in cases}
        missing = required - seen
        reservations = {"tracker.confirm_stop", "usb_storage.confirm"}
        if profile == "tdeck_pro_240x320_pcm512a":
            reservations.add("cellular.status")
        assert not (seen - required) and missing <= reservations, (profile, seen - required, missing)
        inventory[profile] = dict(registered=len(required), observed=len(seen), missing=sorted(missing),
                                  pairs=len(cases), exact=sum(r["diff_pixels"] == 0 for r in cases))
    summary = dict(profiles=inventory, pairs=len(data), exact=sum(r["diff_pixels"] == 0 for r in data),
                   distinct_states=len({t[:3] for t in keys}), distinct_frames=len({r["native_sha256"] for r in data}),
                   fixtures=dict(Counter(r["fixture"] for r in data)))
    for name, obj in (("summary", summary), ("comparisons", data)):
        (out / (name + ".json")).write_text(json.dumps(obj, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--color", type=Path, required=True)
    parser.add_argument("--compact", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    audit(args.color, args.compact, args.out)
