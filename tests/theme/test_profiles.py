"""Exercise the same build-time pairing gate as ESP firmware."""
from pathlib import Path
import sys
import tempfile
import unittest
from copy import deepcopy

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import theme_bundle as bundle
import theme_firmware as firmware
import theme_profiles as profiles


class ProfileTests(unittest.TestCase):
    def test_directory_matches_firmware(self):
        sdk = profiles.layout
        header = sdk.ROOT / "modules/ui_shared/include/ui/theme/layout_routes.inc"
        self.assertEqual(header.read_text(encoding="ascii"), sdk.include())
        self.assertEqual(len(sdk.ROUTES), len({r["route"] for r in sdk.ROUTES}))
        for number, profile in enumerate(profiles.PROFILES, 1):
            factory, term = profiles.records(profile)
            for record in (factory, term):
                self.assertEqual(record[44:76], sdk.CONTRACT)
                self.assertEqual(record[38], len(sdk.registry(number)))
                self.assertEqual(record[39], sdk.DIRECTORY.size)
                self.assertEqual(int.from_bytes(record[40:42], "little"), sdk.HEADER_SIZE)
                self.assertEqual(int.from_bytes(record[42:44], "little"), len(record))
                entries = list(sdk.DIRECTORY.iter_unpack(record[sdk.HEADER_SIZE:]))
                for route, (uid, count, _, primary, alternate) in zip(sdk.registry(number), entries):
                    self.assertEqual(uid, route["id"])
                    self.assertEqual(count, len(sdk.slots(route)))
                    if record == factory or route["kind"] == "Fixed":
                        self.assertEqual(primary + alternate, bytes(8))
                    else:
                        self.assertNotEqual(primary, alternate, (profile, route["route"]))

    def test_layout_rejects_unsafe_input(self):
        profile = "tdeck_full"
        original = profiles.source(profile, True)
        broken = [
            lambda p: p.pop("map.workspace"),
            lambda p: p.update({"mono.map": "native"}),
            lambda p: p["shell.dashboard"].update(columns=True),
            lambda p: p["shell.dashboard"].update(columns=5),
            lambda p: p["shell.dashboard"].update(rows=1),
            lambda p: p["shell.dashboard"].update(gap=7),
            lambda p: p["shell.dashboard"].update(children=[]),
            lambda p: p["map.workspace"]["fixed"].pop(),
            lambda p: p["map.workspace"].update(type="stack"),
            lambda p: p["map.workspace"].update(gap=9),
            lambda p: p["map.workspace"].update(gap=-1),
            lambda p: p["map.workspace"]["children"][0].update(callback="navigate"),
            lambda p: p["chat.inbox"]["children"][0]["group"].pop(),
            lambda p: p["chat.inbox"].update(children=p["chat.inbox"]["children"][:1] * 2),
            lambda p: p["chat.compose"]["children"][0].update(type="column"),
            lambda p: p["themes.activate"]["children"][0]["children"].pop(),
            lambda p: p.update({"shell.boot": p["shell.dashboard"]}),
        ]
        for index, mutate in enumerate(broken):
            data = deepcopy(original)
            mutate(data["layouts"])
            with self.subTest(case=index), self.assertRaises(ValueError):
                profiles.compile_profile(profile, True, data)
        data = deepcopy(original)
        data["alternate"]["chat.inbox"]["children"].append({"slot": "unknown"})
        with self.assertRaises(ValueError):
            profiles.compile_profile(profile, True, data)
        with self.assertRaises(ValueError):
            profiles.unique([("type", "row"), ("type", "column")])

    def test_sparse_alternate_inherits_primary(self):
        profile = "tdeck_full"
        data = profiles.source(profile, True)
        data["alternate"] = {"map.workspace": "native"}
        record = profiles.compile_profile(profile, True, data)
        rows = list(profiles.layout.DIRECTORY.iter_unpack(record[80:]))
        self.assertEqual(rows[0][3], rows[0][4])
        self.assertNotEqual(rows[1][3], rows[1][4])
        self.assertEqual(rows[1][4], bytes(4))

    def test_all_sources(self):
        self.assertEqual(set(firmware.TARGETS.values()), set(profiles.PROFILES))
        for number, profile in enumerate(profiles.PROFILES, 1):
            for term, record in enumerate(profiles.records(profile)):
                self.assertEqual(len(record), 80 + 12 * len(profiles.layout.registry(number)))
                self.assertEqual(record[:7], b"TMTB\x02" + bytes([number, term]))
                data = profiles.source(profile, term)
                data["palette"]["ink"] = data["palette"]["canvas"]
                with self.assertRaises(ValueError):
                    profiles.compile_profile(profile, term, data)
                data = profiles.source(profile, term)
                data["action"] = "settings.apply"
                with self.assertRaises(ValueError):
                    profiles.compile_profile(profile, term, data)

    def test_trust_boundary(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            key = Ed25519PrivateKey.generate()
            public = out / "pub.pem"
            public.write_bytes(key.public_key().public_bytes(
                serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))
            for signed in (False, True):
                root = out / str(signed)
                profile = "tdeck_full"
                bundle._assemble(root, profile, key if signed else None)
                path = public if signed else None
                header = firmware.build(root, "tdeck", path)
                self.assertIn('kProfile = "tdeck_full"', header)
                self.assertLess(header.index("/assets.index"), header.index("/theme.tmb"))
                with self.assertRaises((ValueError, FileNotFoundError)):
                    firmware.build(root, "tdeck", None if signed else public)
                sd = root / profile / "sd"
                term = next(sd.rglob("theme.tmb"))
                term.write_bytes(term.read_bytes() + b"x")
                if signed:
                    self.assertEqual(header, firmware.build(root, "tdeck", path))
                    sd.rename(sd.with_name("card-removed"))
                    self.assertEqual(header, firmware.build(root, "tdeck", path))
                    self.assertNotIn("/packs/themes/", header)
                else:
                    with self.assertRaises(ValueError):
                        firmware.build(root, "tdeck", path)


if __name__ == "__main__":
    unittest.main()
