"""Exercise the installed command against isolated, disposable signed media."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def check(binary: Path, media: Path, root: Path, profile: str, other: str) -> None:
    def run(*args, ok=True):
        result = subprocess.run([binary, "--profile", profile, *args], capture_output=True, text=True,
                                env=dict(os.environ, TRAIL_MATE_THEME_HOME=str(root)))
        if result.returncode != (0 if ok else 1):
            raise AssertionError((profile, args, result.stdout, result.stderr, result.returncode))
        return result.stdout.strip()

    trust = root / "trusted.pem"
    shutil.copyfile(media / "trusted.pem", trust)
    assert run("status") == "builtin.default primary"
    folder = root / profile
    files = sorted((media / profile / "available").glob("*.tmtl"))
    assert len(files) == 4
    foreign = next((media / other / "available").glob("*.tmtl"))
    run("offer", foreign, ok=False)
    for file in files:
        run("offer", file)
        run("offer", file, ok=False)
    inbox = folder / "available"
    fake = inbox / foreign.name.replace(other, profile)
    saved = fake.read_bytes()
    shutil.copyfile(foreign, fake)
    assert len(run("list").splitlines()) == 3
    fake.unlink()
    fake.symlink_to(foreign)
    assert len(run("list").splitlines()) == 3
    fake.unlink()
    fake.write_bytes(saved)
    rows = run("list").splitlines()
    assert len(rows) == 4 and all("available routes=" in r for r in rows)
    names = [row.split()[0] for row in rows]
    for name in names:
        run("activate", name, ok=False)
        run("install", name)
        run("install", name, ok=False)
        run("activate", name)
        assert run("status") == name + " primary"
        run("activate", name, "alternate")
        assert run("status") == name + " alternate"
        run("remove", name, ok=False)
        run("restore")
        assert run("status") == "builtin.default primary"
        run("remove", name)
        assert name + " available" in run("list")
    a, b = names[:2]
    for name in (a, b):
        run("install", name)
        run("activate", name)
    run("remove", a, ok=False)
    assert a + " installed previous" in run("list")
    installed = folder / "installed" / files[1].name
    original = installed.read_bytes()
    installed.write_bytes(original[:-1] + bytes([original[-1] ^ 1]))
    assert run("status", ok=False) == "builtin.default primary"
    installed.write_bytes(original)
    assert run("status") == b + " primary"
    trust.unlink()
    assert run("status", ok=False) == "builtin.default primary"
    assert not run("list", ok=False)
    shutil.copyfile(media / "trusted.pem", trust)
    (folder / "selection").write_text("../../bad@1.0.0 " + "a" * 64 + " 0 builtin.default - 0\n")
    assert run("status", ok=False) == "builtin.default primary"
    run("restore")
    run("remove", a)
    run("remove", b)
    print(profile, "verified", *names)


if __name__ == "__main__":
    cli, fixture = map(Path, sys.argv[1:])
    if not __debug__ or not (fixture / "trusted.pem").is_file():
        raise SystemExit("Run with assertions enabled and point THEME_TEST_MEDIA at prepare.py output")
    profiles = ["linux_t_display_cm0", "linux_uconsole", "linux_cardputer_zero"]
    with tempfile.TemporaryDirectory() as tmp:
        for index, target in enumerate(profiles):
            check(cli, fixture, Path(tmp), target, profiles[index - 1])
        subprocess.run([cli.parent / "check-theme-library"], check=True,
                       env=dict(os.environ, TRAIL_MATE_THEME_HOME=tmp))
