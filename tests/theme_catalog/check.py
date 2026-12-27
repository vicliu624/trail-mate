"""Exercise the actual ESP-IDF pack catalog offline with local cJSON sources."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[2]


def run():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cjson-dir", type=Path, required=True,
                        help="ESP-IDF components/json/cJSON or another local cJSON checkout")
    args = parser.parse_args()
    cjson = args.cjson_dir.resolve()
    host = ROOT / "tests/theme_catalog"
    with tempfile.TemporaryDirectory() as name:
        work = Path(name)
        # Substitute only the hardware dependencies of the full translation unit.
        for header in ("ui/localization.h", "ui/support/lvgl_fs_utils.h", "esp_heap_caps.h",
                       "freertos/FreeRTOS.h", "freertos/semphr.h", "freertos/task.h", "miniz.h"):
            path = work / header
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_text("#pragma once\n")
        flags = ["-g", "-fsanitize=address,undefined", "-fno-pie"]
        subprocess.run(["cc", *flags, "-c", str(cjson / "cJSON.c"), "-o", "cJSON.o"],
                       cwd=work, check=True)
        subprocess.run(["c++", "-std=c++17", *flags, "-no-pie", "-I.", "-I" + str(cjson),
                        "-I" + str(ROOT / "modules/core_sys/include"),
                        "-I" + str(ROOT / "modules/ui_shared/include"),
                        "-I" + str(ROOT / "platform/esp/idf_common/include"),
                        "-I" + str(ROOT / "platform/esp/arduino_common/src/ui/runtime"),
                        str(host / "test_catalog.cpp"), "cJSON.o", "-lmbedcrypto", "-o", "catalog"],
                       cwd=work, check=True)
        catalog = json.loads((ROOT / "site/data/packs.json").read_text(encoding="utf-8"))
        items = catalog["packages"]
        items.extend([
            {"id": "font", "package_type": "font-bundle", "archive": {"path": "font.zip"},
             "provides": {"themes": []}, "tags": ["theme"]},
            {"id": "ime", "package_type": "ime-bundle", "archive": {"path": "input.zip"}},
        ])
        kept = len(items)
        items.extend({"id": f"hidden-{i}", **item} for i, item in enumerate([
            {"package_type": "theme-bundle"},
            {"package_type": "THEME"},
            {"package_type": "ui-theme"},
            {"kind": "Theme"},
            {"archive": {"path": "term.TMT?version=1#download"}},
            {"archive": {"layout": "theme-bundle"}},
            {"archive": {"path": "term%2Etmt"}},
            {"provides": {"themes": [{"id": "trailmate.term"}]}},
        ]))
        (work / "packs.json").write_text(json.dumps(catalog), encoding="utf-8")
        paths = ["payload/fonts/us/font.bin", "payload/themes/other/theme.ini",
                 "payload/index/theme-index.a", "payload/locales/../themes/a",
                 "payload/ime/../index/theme-state.b", "payload/ime/term.tmt",
                 "payload/fonts/..\\themes/unknown", "payload//themes/a"]
        for i, path in enumerate(paths):
            with ZipFile(work / f"{i}.zip", "w") as archive:
                archive.writestr("payload/locales/en/manifest.ini", "ok")
                archive.writestr("payload/ime/k/manifest.ini", "ok")
                archive.writestr(path, "test")
        subprocess.run([str(work / "catalog"), str(kept), str(len(paths))], cwd=work, check=True)


if __name__ == "__main__":
    run()
