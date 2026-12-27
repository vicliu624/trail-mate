"""Capture existing page fixtures in both styles without modifying widgets."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from theme_profiles import records


def preview(binary, out, profile, width, height):
    directory = out / profile
    directory.mkdir(parents=True, exist_ok=True)
    for i, mode in enumerate(("original", "default", "term")):
        env = os.environ.copy()
        env.pop("TM_TEST_THEME", None)
        if i:
            record = directory / (mode + ".tmb")
            record.write_bytes(records(profile)[i - 1])
            env["TM_TEST_THEME"] = str(record)
        subprocess.run([binary, str(width), str(height), directory / mode], env=env, check=True)
    files = list(directory.glob("original-*.ppm"))
    if len(files) < 7:
        raise RuntimeError("Missing UI captures")
    for image in files:
        original = image.read_bytes()
        suffix = image.name[len("original"):]
        if (directory / ("default" + suffix)).read_bytes() != original:
            raise RuntimeError("Default changed: " + suffix)
        if (directory / ("term" + suffix)).read_bytes() == original:
            raise RuntimeError("Term not applied: " + suffix)
    print(profile, len(files), "native matches, Term differs")


if __name__ == "__main__":
    for target, w, h in [("tdeck_full", 320, 240), ("pager_compact_sx1262", 480, 222)]:
        preview(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), target, w, h)
