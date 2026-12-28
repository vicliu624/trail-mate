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
    # Sections -> Themes -> Installed / Uninstalled. Each directory ends
    # with Refresh and Back before the detail actions.
    groups = "e!"
    installed = groups + "!"
    uninstalled = groups + "+!"
    install = "+" * (len(releases) + 2)
    primary = "+++"  # one installed row, Refresh, Back
    confirm = "!+!"
    sections = capture("sections", "e")
    directory = capture("groups", groups)
    assert sections != directory != capture("empty-installed", installed)
    capture("decline", uninstalled + install + "!~")
    assert status("list").splitlines() == releases
    # Return through both levels, then reopen the last group from Back.
    capture("install", installed + "~~!+!~!" + install + confirm)
    assert status("list").startswith(first + " installed ")
    assert status() == "builtin.default primary"
    capture("primary", installed + primary + confirm)
    assert status() == first + " primary"
    main = capture("launcher", "")
    capture("alternate", installed + primary + "+" + confirm)
    assert status() == first + " alternate"
    assert main != capture("other", "")
    # The active release has no Uninstall action. Restore and restart first.
    capture("restore", installed + primary + "++" + confirm)
    assert status() == "builtin.default primary"
    capture("remove", installed + primary + "++" + confirm)
    assert status("list").splitlines() == releases
    # Installing the second offer selects it as the only installed row.
    # After uninstall, it must be selected again at its old offer position.
    if len(releases) > 1:
        second = releases[1].split()[0]
        add_second = install[1:] + confirm
        capture("follow", uninstalled + "+!" + add_second + primary + "++" + confirm + add_second)
        assert status("list").splitlines()[1].startswith(second + " installed ")
        assert status("list").splitlines()[0] == releases[0]


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        exercise(*sys.argv[1:], Path(directory))
