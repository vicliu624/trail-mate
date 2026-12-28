"""Linux SDK and signed TMLX regression tests. No device or permanent signing key."""
import io
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from scripts import theme_linux as linux

LIBRARY = ROOT / "themes"
CM0, UCONSOLE, ZERO = "linux_t_display_cm0", "linux_uconsole", "linux_cardputer_zero"
TERM = LIBRARY / "official/trailmate.term/linux" / CM0 / "theme.json"
PICNIC = LIBRARY / "community/bluegum.picnic"


class LinuxThemeTests(unittest.TestCase):
    def test_linux_projects(self):
        targets = {CM0: (1, 8), UCONSOLE: (2, 8), ZERO: (3, 1)}
        self.assertEqual(set(linux.TARGETS), targets.keys())
        self.assertFalse(set(targets).intersection(linux.profiles.PROFILES))
        self.assertFalse((LIBRARY / "community/dispatch.950/linux").exists())
        self.assertEqual(linux.HEADER.size, 72)
        modes = {"trailmate.term": "grid", "bluegum.picnic": "rail",
                 "grove.quest": "pages", "wasteland.rad09": "list"}
        key = Ed25519PrivateKey.generate()
        for profile, (device, family) in targets.items():
            art_sets = set()
            variants = set()
            for identity, mode in modes.items():
                with self.subTest(profile=profile, theme=identity):
                    project = LIBRARY / ("official" if identity == "trailmate.term" else "community") / identity
                    path = project / "linux" / profile / "theme.json"
                    data = json.loads(path.read_text(encoding="utf-8"))
                    self.assertEqual(data["theme"], identity)
                    filename, payload = linux.linux_payload(path, profile)
                    raw = payload + key.sign(payload)
                    self.assertEqual(linux.linux_verify(raw, profile, key.public_key()), filename)
                    self.assertEqual(filename, f"{identity}-{data['version']}-{profile}.tmtl")
                    self.assertEqual(payload[:6], b"TMLX\x01" + bytes([device]))
                    size, = struct.unpack_from("<H", payload, 6)
                    layout = payload[72:72+size]
                    self.assertEqual(layout[5], family)
                    self.assertEqual(layout[38], len(data["layouts"]))
                    self.assertEqual(linux.profiles.layout.dashboard_modes(layout)[0],
                                     linux.profiles.layout.DASHBOARD[mode])
                    self.assertNotEqual(data["layouts"]["shell.dashboard"], data["alternate"]["shell.dashboard"])
                    if data["appearance"] == "custom":
                        self.assertIn(b"TMD1", layout)
                        for route in linux.profiles.layout.registry(family):
                            choices = linux.profiles.layout.interaction_options(family, route, custom=True)
                            if choices:
                                name = route["route"]
                                primary = data["layouts"][name]
                                for page in (primary, data["alternate"].get(name, primary)):
                                    self.assertIn(page.get("interaction"), choices, name)
                        variants.add(tuple(data["layouts"][name]["interaction"] for name in (
                            "gps.sky_plot", "map.workspace", "chat.inbox")))
                    art = payload[72+size:]
                    self.assertEqual(len(art), linux.ART_BYTES)
                    self.assertEqual(len(art), 40 * 12 + sum(3*w*h for w, h in linux.assets.SD_GEOMETRY))
                    art_sets.add(linux.bundle.sha(art))
            self.assertEqual(len(art_sets), 4)
            self.assertEqual(variants, {("inspect", "floating", "preview"), ("scope", "palette", "tiles"),
                                        ("signals", "rail", "ledger")})

    def test_linux_signatures(self):
        key = Ed25519PrivateKey.generate()
        public = key.public_key()
        _, payload = linux.linux_payload(TERM)
        raw = payload + key.sign(payload)
        with self.assertRaisesRegex(ValueError, "signature"):
            linux.linux_verify(raw, CM0, Ed25519PrivateKey.generate().public_key())
        for other in (UCONSOLE, ZERO, "p4_tft_touch"):
            with self.assertRaises(ValueError):
                linux.linux_verify(raw, other, public)
        for pos in (5, 8, 56, 72, 72 + 80, len(payload) - 1, len(raw) - 1):
            damaged = bytearray(raw)
            damaged[pos] ^= 1
            with self.assertRaisesRegex(ValueError, "signature"):
                linux.linux_verify(bytes(damaged), CM0, public)
        # Even a valid signature cannot grant a malformed layout or image dimensions.
        for pos in (0, 4, 5, 6, 25, 65, 72 + 5, 72 + 80, len(payload) - linux.ART_BYTES + 4):
            damaged = bytearray(payload)
            damaged[pos] ^= 1
            with self.subTest(pos=pos), self.assertRaises(ValueError):
                linux.linux_verify(bytes(damaged) + key.sign(bytes(damaged)), CM0, public)
        for malformed in (b"", payload + b"x", payload[:-1]):
            with self.assertRaises(ValueError):
                linux.linux_verify(malformed + key.sign(malformed), CM0, public)

    def test_linux_source_errors(self):
        with self.assertRaises(ValueError):
            linux.linux_payload(TERM, UCONSOLE)
        data = json.loads(TERM.read_text(encoding="utf-8"))
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "theme.json"
            for update in ({"theme": "builtin.default"}, {"theme": "Example"}, {"theme": "a..b"},
                           {"theme": "x" * 48}, {"version": "01.2.0"}, {"version": "1.0.0-stable"},
                           {"version": "123456789012.0.0"}, {"profile": "tdeck_full"},
                           {"profile": "pager_compact_sx1262"}, {"layouts": {}}, {"unknown": 1}):
                path.write_text(json.dumps(data | update), encoding="utf-8")
                with self.subTest(update=update), self.assertRaises(ValueError):
                    linux.linux_payload(path)
            path.write_text('{"theme":"a","theme":"b"}', encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "duplicate"):
                linux.linux_payload(path)
            path = Path(tmp) / "linux" / UCONSOLE / "theme.json"
            path.parent.mkdir(parents=True)
            path.write_text(json.dumps(data), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "directory"):
                linux.linux_payload(path)

    def test_linux_art_errors(self):
        source = PICNIC / "linux" / ZERO / "theme.json"
        with tempfile.TemporaryDirectory() as tmp:
            images = Path(tmp) / "images"
            shutil.copytree(PICNIC / "images", images)
            shutil.copyfile(images / "8.png", images / "hero.png")
            _, payload = linux.linux_payload(source, images=images)
            self.assertIn(b"TMD1\x01", payload)
            (images / "29.png").unlink()
            with self.assertRaisesRegex(ValueError, "40"):
                linux.linux_payload(source, images=images)
            shutil.copyfile(images / "18.png", images / "29.png")
            with self.assertRaisesRegex(ValueError, "64x64"):
                linux.linux_payload(source, images=images)
            (images / "1.bin").write_bytes(b"x")
            with self.assertRaisesRegex(ValueError, "Unexpected"):
                linux.linux_payload(source, images=images)

    def test_linux_init(self):
        with tempfile.TemporaryDirectory() as tmp:
            project = Path(tmp) / "project"
            linux.linux_init(project, list(linux.TARGETS), "example.trail", "1.0.0", "custom", "rail")
            self.assertEqual(len(list((project / "images").glob("*.png"))), 40)
            native, _ = linux.linux_art("native", None)
            for profile in linux.TARGETS:
                path = project / "linux" / profile / "theme.json"
                name, payload = linux.linux_payload(path, profile)
                self.assertEqual(name, f"example.trail-1.0.0-{profile}.tmtl")
                self.assertEqual(payload[-linux.ART_BYTES:], native)
            with self.assertRaises(FileExistsError):
                linux.linux_init(project, [CM0], "example.native", "1.0.0", "native", None)
            project = Path(tmp) / "native"
            linux.linux_init(project, [CM0], "example.native", "1.0.0", "native", None)
            _, payload = linux.linux_payload(project / "linux" / CM0 / "theme.json")
            self.assertEqual(payload[72:79], b"TMTB\x03\x08\x00")
            self.assertEqual(payload[-linux.ART_BYTES:], native)

    def test_linux_cli(self):
        command = [sys.executable, "-B", str(ROOT / "scripts/theme_linux.py")]
        sdk = json.loads(subprocess.check_output([*command, "sdk"]))
        self.assertEqual(sdk["targets"].keys(), linux.TARGETS.keys())
        self.assertEqual(len(sdk["images"]), 40)
        subprocess.check_output([*command, "check", "--profile", CM0, "--source", str(TERM)])
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp)
            key = Ed25519PrivateKey.generate()
            public = output / "trusted.pem"
            public.write_bytes(key.public_key().public_bytes(
                serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))
            args = ["theme_linux.py", "pack", "--source", str(TERM), "--private-key", "memory",
                    "--out", tmp, "--profile", CM0]
            with patch.object(sys, "argv", args), patch.object(sys, "stdout", io.StringIO()), \
                    patch.object(linux.bundle, "_key", return_value=key):
                linux.linux_main()
            path, = output.glob("*.tmtl")
            verify = [*command, "verify", "--public-key", str(public), "--profile", CM0, "--package"]
            self.assertIn(b"verified", subprocess.check_output([*verify, str(path)]))
            with self.assertRaises(FileExistsError):
                linux.linux_pack(TERM, output, key)
            bad = path.rename(output / "other.tmtl")
            result = subprocess.run([*verify, str(bad)], capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(b"Expected package name", result.stderr)
