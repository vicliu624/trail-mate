"""Compare RGB565 frames from fresh native and signed SD theme processes."""
import argparse
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "scripts"))
import theme_bundle as bundle

INDEX = {r["id"]: r for r in json.loads((ROOT / "themes/layouts/routes.json").read_text())}
PROFILES = (
    "tdeck_full", "twatch_compact", "pager_compact_sx1262", "pager_compact_lr1121",
    "tab5_touch", "p4_tft_touch", "p4_amoled_touch",
)

# Each tuple supplies the route ID, simulator entry point and production state(s).
# No new views are drawn by this harness.
STATES = [
    (1, 10, "initial last"), (2, 15, "map menu"), (3, 5, "inbox"),
    (4, 6, "conversation queued sending sent delivered failed unverified"),
    (5, 7, "editor"), (6, 11, "settings"), (7, 11, "menu"),
    (8, 8, "sections languages installed uninstalled"), (9, 8, "package"), (10, 8, "review"), (11, 15, "map"),
    (31, 10, "splash"), (32, 17, "help"), (33, 10, "saver"), (35, 10, "notification"),
    (36, 10, "progress"), (37, 10, "pairing"), (38, 10, "incoming"),
    (39, 7, "english"), (40, 7, "symbols"),
    (41, 11, "password"), (42, 12, "directory"), (43, 12, "contact"),
    (44, 13, "empty joined"), (45, 13, "member"), (46, 13, "editor"), (47, 13, "confirm"),
    (48, 15, "elevation"), (49, 15, "position"), (50, 1, "sky"), (51, 14, "tracker"),
    (53, 9, "directory"), (54, 9, "home browser"), (55, 16, "overview"), (56, 16, "selection"),
    (57, 16, "confirm"), (58, 11, "protocol"), (59, 11, "name"), (60, 11, "scan"),
    (61, 11, "ssid"), (62, 11, "maintenance"), (63, 11, "reset"), (66, 8, "progress"),
    (67, 8, "preview"), (68, 8, "restore"), (69, 2, "usb"), (71, 3, "walkie"),
    (72, 4, "sstv"), (73, 0, "calculator"), (74, 18, "cancel"), (75, 12, "node"),
    (76, 21, "agenda"), (77, 19, "library playing"), (78, 20, "list"), (79, 11, "companion"),
    (80, 10, "info success error"),
    (81, 10, "ping"), (82, 10, "busy"),
    (83, 13, "members"), (84, 5, "inbox"),
    (85, 6, "conversation queued sending sent delivered failed unverified"), (86, 14, "delete"),
]


def capture(binary, media, out, mode, route_id, page, state):
    frame = out / f"{mode}.png"
    with tempfile.TemporaryDirectory(dir=out) as work:
        folder = Path(work)
        (folder / "data").symlink_to(ROOT / "tools/web_simulator/data", target_is_directory=True)
        for name in ("ffat", "sd"):
            shutil.copytree(media / name, folder / name)
        if state == "theme-uninstalled":
            # Move only Term to the offered group on this private test card.
            archive, = media.glob("trailmate.term-*.tmt")
            for operation in ("uninstall", "offer"):
                bundle.verify_bundle(archive, binary.name, media.parent / "test.pem", folder / "sd",
                                     operation=operation)
        shutil.copytree(folder / "data/sd", folder / "sd", dirs_exist_ok=True)
        with (out / f"{mode}.log").open("wb") as log:
            subprocess.run([binary, mode, str(page), frame, str(route_id), state],
                           cwd=folder, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=35)
        if state in ("pack-installed", "pack-uninstalled"):
            detail = (folder / "detail.png").replace(out / f"{mode}-detail.png")
            if mode == "external":
                assert detail.read_bytes() == (out / "native-detail.png").read_bytes()
        if state in ("theme-installed", "theme-uninstalled"):
            # The active theme name varies across boots. Check the dashboard
            # sample independently of the release caption and toolbar.
            from PIL import Image
            samples = []
            for name in (("preview", "alternate", "next") if state == "theme-installed" else ("preview",)):
                path = (folder / f"{name}.png").replace(out / f"{mode}-{name}.png")
                with Image.open(path) as image:
                    samples.append(image.crop((8, 32, 264, 160)).tobytes())
                if mode == "external":
                    with Image.open(out / f"native-{name}.png") as native:
                        assert samples[-1] == native.crop((8, 32, 264, 160)).tobytes()
            assert len(set(samples)) == len(samples)
    dimensions = struct.unpack(">II", frame.read_bytes()[16:24])
    pixels = Path(str(frame) + ".rgb565")
    raw = pixels.read_bytes()
    assert len(raw) == 2 * dimensions[0] * dimensions[1]
    assert raw != raw[:2] * (len(raw) // 2), "Uniform frame"
    pixels.unlink()
    return dimensions, raw


def compare(binary, media, out, route_id, page, state):
    shape, first = capture(binary, media, out, "native", route_id, page, state)
    other, second = capture(binary, media, out, "external", route_id, page, state)
    assert shape == other
    different = 0
    if first != second:
        different = sum(x != y for x, y in zip(memoryview(first).cast("H"), memoryview(second).cast("H")))
    result = {
        "profile": binary.name, "route": INDEX[route_id]["route"], "state": state,
        "symbol": INDEX[route_id]["symbol"], "width": shape[0], "height": shape[1],
        "native_sha256": hashlib.sha256(first).hexdigest(),
        "external_sha256": hashlib.sha256(second).hexdigest(), "diff_pixels": different,
        "fixture": "tests/theme_parity/color", "path": f"{binary.name}/{out.name}",
    }
    if route_id in (10, 67, 68):
        def label(mode):
            log = (out / f"{mode}.log").read_text()
            return tuple(map(int, re.search(r"Active label: (\d+) (\d+) (\d+) (\d+)", log).groups()))

        def control(mode):
            pixels = out / f"{mode}.png.control.rgb565"
            raw = pixels.read_bytes()
            pixels.unlink()
            assert len(raw) == len(first)
            return raw

        x1, y1, x2, y2 = label("native")
        assert (x1, y1, x2, y2) == label("external")
        outside = 0
        if different:
            for i, (a, b) in enumerate(zip(memoryview(first).cast("H"), memoryview(second).cast("H"))):
                if a != b and not (x1 <= i % shape[0] <= x2 and y1 <= i // shape[0] <= y2):
                    outside += 1
        result["active_label"] = [x1, y1, x2, y2]
        result["diff_outside_active_label"] = outside
        native_control = control("native")
        external_control = control("external")
        assert native_control == external_control and native_control != first and external_control != second
        result["same_title_sha256"] = hashlib.sha256(native_control).hexdigest()
        result["notes"] = "Active theme names differ by design. Full-frame hashes and differences are unmasked."
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--media", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--profiles", nargs="+", choices=PROFILES, default=PROFILES)
    parser.add_argument("--only", type=int, nargs="+", choices=sorted(INDEX))
    args = parser.parse_args()
    out = args.out.resolve()
    rows = []
    errors = []
    unreached = []
    for profile in args.profiles:
        media = args.media.resolve() / profile
        binary = args.build.resolve() / profile
        routes = json.loads((media / "native.json").read_text())["layouts"]
        for route_id, page, states in STATES:
            # Watch uses its own shell, interruption dispatcher and editor.
            if profile == "twatch_compact" and route_id in (31, 33, 35, 36, 37, 38, 39, 40, 80, 81, 82):
                continue
            if INDEX[route_id]["route"] not in routes or (args.only and route_id not in args.only):
                continue
            if route_id == 8 and profile.startswith("pager_compact_"):
                states += " theme-installed theme-uninstalled pack-installed pack-uninstalled"
            for state in states.split():
                case = out / profile / f"{route_id:02d}-{state}"
                case.mkdir(parents=True, exist_ok=True)
                try:
                    row = compare(binary, media, case, route_id, page, state)
                    if row["diff_pixels"]:
                        print(profile, case.name, row["diff_pixels"], "different pixels")
                    rows.append(row)
                except (AssertionError, subprocess.SubprocessError) as exc:
                    print(profile, case.name, "failed", exc)
                    errors.append({"profile": profile, "route": INDEX[route_id]["route"], "state": state})
        observed = {r["route"] for r in rows if r["profile"] == profile}
        unreached.extend({"profile": profile, "route": name} for name in routes if name not in observed)
        if not args.only and profile != "twatch_compact":
            for name in sorted(set(routes) - observed - {"tracker.confirm_stop", "usb_storage.confirm"}):
                if not any(e["profile"] == profile and e["route"] == name for e in errors):
                    errors.append({"profile": profile, "route": name, "state": "no capture"})
        print(profile, "complete", flush=True)
    out.mkdir(parents=True, exist_ok=True)
    (out / "observations.json").write_text(json.dumps(rows, indent=2) + "\n")
    (out / "errors.json").write_text(json.dumps(errors, indent=2) + "\n")
    (out / "unreached.json").write_text(json.dumps(unreached, indent=2) + "\n")
    print(len(rows), "captured pairs,", len(errors), "failed pairs")
    return int(bool(errors or any(r.get("diff_outside_active_label", r["diff_pixels"]) for r in rows)))


if __name__ == "__main__":
    raise SystemExit(main())
