"""Run the real boot UI against a generated FFat + SD pair on a Linux host."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "theme_integration"))
from check import theme_bundle, theme_firmware, write_factory_reference  # noqa: E402


def run():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lvgl-dir", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    args = parser.parse_args()
    build = args.build.resolve()
    build.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as directory:
        pair = Path(directory)
        profile = theme_firmware.TARGETS["tdeck"]
        theme_bundle._assemble(pair, profile, None)
        header = theme_firmware.build(pair, "tdeck", None)
        (build / "theme_pair.h").write_text(header, encoding="ascii")
        write_factory_reference(pair / profile)
        subprocess.run(["cmake", "-G", "Ninja", "-S", str(HERE / "boot"),
                        "-B", str(build), f"-DLVGL_DIR={args.lvgl_dir.resolve()}"], check=True)
        subprocess.run(["cmake", "--build", str(build), "--parallel", "5",
                        "--target", "test_boot"], check=True)
        for case in ("default", "late", "term", "grid", "restore", "factory"):
            subprocess.run([str(build / "test_boot"), case], cwd=pair / profile, check=True)


if __name__ == "__main__":
    run()
