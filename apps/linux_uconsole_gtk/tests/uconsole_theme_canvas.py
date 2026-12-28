"""Exercise the production uConsole canvas through keyboard input and fresh launches."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def exercise(canvas, cli, fixture, root):
    home = root / "themes"
    shutil.copytree(fixture, home)
    env = dict(os.environ, TRAIL_MATE_THEME_HOME=str(home), TRAIL_MATE_RUNTIME_MODE="demo",
               TRAIL_MATE_SETTINGS_ROOT=str(root / "settings"), TRAIL_MATE_SD_ROOT=str(root / "sd"),
               TRAIL_MATE_CACHE_ROOT=str(root / "cache"))

    def capture(name, keys):
        image = root / (name + ".png")
        subprocess.run([canvas, image, keys], env=env, check=True)
        assert image.stat().st_size > 1000
        return image.read_bytes()

    def status(action="status"):
        return subprocess.check_output([cli, "--profile", "linux_uconsole", action],
                                       env=env, text=True).strip()

    releases = status("list").splitlines()
    assert releases and all(" available " in row for row in releases)
    first = releases[0].split()[0]
    assert status() == "builtin.default primary"
    # From the first entry, visit remaining entries and Refresh before Install.
    first_action = "+" * (len(releases) + 1)
    confirm = "!+!"
    capture("decline", "e" + first_action + "!~")
    assert status("list").splitlines() == releases
    capture("install", "e" + first_action + confirm)
    assert status("list").startswith(first + " installed ")
    assert status() == "builtin.default primary"
    capture("primary", "e" + first_action + confirm)
    assert status() == first + " primary"
    main = capture("launcher", "")
    capture("alternate", "e" + first_action + "+" + confirm)
    assert status() == first + " alternate"
    assert main != capture("other", "")
    # The active release has no Uninstall action. Restore and restart first.
    capture("restore", "e" + first_action + "++" + confirm)
    assert status() == "builtin.default primary"
    capture("remove", "e" + first_action + "++" + confirm)
    assert status("list").splitlines() == releases


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        exercise(*sys.argv[1:], Path(directory))
