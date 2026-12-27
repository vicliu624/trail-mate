"""Compile the portable store and exercise real offline fixtures under ASan and UBSan."""

from pathlib import Path
import os
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from scripts.theme_bundle import PROFILES  # noqa: E402


def check():
    with tempfile.TemporaryDirectory() as temp:
        exe = Path(temp) / "theme_store"
        subprocess.run([
            os.environ.get("CXX", "g++"), "-std=c++17", "-Wall", "-Wextra", "-Werror",
            "-fno-omit-frame-pointer", "-fsanitize=address,undefined", "-fno-pie",
            "-no-pie", "-Imodules/ui_shared/include", "tests/theme_store/test_store.cpp",
            "-lcrypto", "-o", str(exe),
        ], cwd=ROOT, check=True)
        subprocess.run([sys.executable, "-B", "scripts/theme_bundle.py", "fixture",
                        "--out", temp], cwd=ROOT, check=True)
        for number, profile in enumerate(PROFILES, 1):
            subprocess.run([str(exe), str(number)], cwd=Path(temp) / profile, check=True)
        print(f"Store recovery and fault injection passed for {len(PROFILES)} profiles")


if __name__ == "__main__":
    check()
