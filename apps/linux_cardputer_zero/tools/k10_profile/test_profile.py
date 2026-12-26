import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zlib

spec = importlib.util.spec_from_file_location("k10", Path(__file__).with_name("profile.py"))
k10 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(k10)


class ProfileTests(unittest.TestCase):
    def test_selection(self):
        peer = bytes.fromhex("010203040506")
        payload = bytes(8) + bytes.fromhex("010001000e00") + b"radio.uvk10pro" + peer + b"\0\1"
        def encode(body):
            return b"TMAPRS01$\0\0\0" + zlib.crc32(body).to_bytes(4, "little") + body
        self.assertTrue(k10.matches(encode(payload), peer))
        self.assertFalse(k10.matches(encode(payload), peer[::-1]))
        self.assertFalse(k10.matches(encode(payload)[:-1], peer))
        self.assertFalse(k10.matches(encode(payload)[:12] + bytes(4) + payload, peer))
        for offset in (8, 10, 14, 34, 35):
            bad = bytearray(payload)
            bad[offset] ^= 1
            self.assertFalse(k10.matches(encode(bad), peer))

    def test_lifecycle(self):
        for baseline in (0, 1):
            calls = []
            value = [baseline]
            def switch(mode=None):
                if mode is not None:
                    calls.append(mode)
                    value[0] = mode
                return value[0]
            with tempfile.TemporaryDirectory() as tmp, patch.object(k10, "ACTIVE", Path(tmp)/"active"), \
                    patch.object(k10, "coex", switch), patch.object(k10, "configure") as params:
                for enabled in (False, True, True, False, False):
                    k10.sync(b"host", b"radio", enabled)
                self.assertEqual([entry.args[2] for entry in params.call_args_list], [500, 42])
                self.assertEqual(calls, [] if baseline else [1, 0])
                self.assertFalse(k10.ACTIVE.exists())


if __name__ == "__main__":
    unittest.main()
