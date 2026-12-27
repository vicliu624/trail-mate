"""Run the production image wrapper against a prebuilt contacts_card_view LVGL."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
from theme_assets import ASSET_NAMES, SOURCE_STEMS, SOURCES, export_assets, unpack_factory

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--lvgl", type=Path, required=True)
parser.add_argument("--library", type=Path, required=True)
args = parser.parse_args()

with tempfile.TemporaryDirectory() as temporary:
    work = Path(temporary)
    includes = [
        "-DTRAIL_MATE_THEME_RUNTIME", "-DLV_CONF_INCLUDE_SIMPLE",
        "-I" + str(args.lvgl.resolve()), "-I" + str(ROOT / "tests/contacts_card_view"),
        "-I" + str(ROOT / "modules/ui_shared/include"),
    ]
    files = [SOURCES / (SOURCE_STEMS.get(name, name) + ".c") for name in ASSET_NAMES]
    (work / "all.c").write_text(
        "".join(f'#include "{path.as_posix()}"\n' for path in files)
        + "const lv_image_dsc_t* const all_images[40] = {"
        + ",".join("&" + name for name in ASSET_NAMES) + "};\n",
        encoding="utf-8",
    )
    binary = work / ("check.exe" if os.name == "nt" else "check")
    subprocess.run([os.getenv("CC", "gcc"), "-std=c11", *includes, "-c", "all.c"], cwd=work, check=True)
    subprocess.run([os.getenv("CXX", "g++"), "-std=c++17", *includes, "-o", binary,
                    Path(__file__).resolve().with_name("test_images.cpp"), "all.o",
                    args.library.resolve(), "-Wl,--wrap=lv_image_set_src"], cwd=work, check=True)
    for term in (False, True):
        folder = work / ("term" if term else "factory")
        export_assets(folder, term)
        if not term:
            # This test uses a stdio-only LVGL wrapper. The integration suite
            # exercises the firmware's compressed file implementation.
            (folder / "assets").mkdir()
            for key, raw in enumerate(unpack_factory((folder / "assets.bin").read_bytes()), 1):
                (folder / "assets" / f"{key}.bin").write_bytes(raw)
        subprocess.run([binary] + (["term"] if term else []), cwd=folder, check=True)
        print(("Term" if term else "Default") + " 40 LVGL image sources passed")
    # Windows may hold a short-lived loader lock after the child exits.
    if os.name == "nt":
        for _ in range(40):
            try:
                binary.unlink()
                break
            except PermissionError:
                time.sleep(0.1)
