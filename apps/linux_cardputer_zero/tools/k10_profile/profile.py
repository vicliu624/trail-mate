"""Optional CM0 coex helper. Only the administrator-selected public peer is eligible."""
import ctypes
import os
from pathlib import Path
import socket
import stat
import struct
import subprocess
import sys
import zlib

RUN = Path("/run/trailmate-k10-local")
ACTIVE = RUN / "active"
APP = "/usr/lib/trailmate-cardputer-zero/trailmate-cardputer-zero"
STORE = Path("/home/pi/.trailmate_cardputer_zero/aprs")


def matches(data, peer):
    return (len(data) == 52 and data[:12] == b"TMAPRS01\x24\0\0\0"
            and zlib.crc32(data[16:]) == int.from_bytes(data[12:16], "little")
            and data[24:27] == b"\x01\x00\x01" and data[27] in (0, 1)
            and data[28:] == b"\x0e\x00radio.uvk10pro" + peer + b"\x00\x01")


def selected(peer):
    try:
        fd = os.open(STORE / "radio.bin", os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        try:
            info = os.fstat(fd)
            if info.st_uid != 1000 or not stat.S_ISREG(info.st_mode) or info.st_size != 52:
                return False
            return matches(os.read(fd, 53), peer)
        finally:
            os.close(fd)
    except OSError:
        return False


def app_running():
    try:
        info = (STORE / "writer.lock").lstat()
        identity = f"{os.major(info.st_dev):02x}:{os.minor(info.st_dev):02x}:{info.st_ino}"
        for line in Path("/proc/locks").read_text().splitlines():
            fields = line.split()
            if len(fields) > 5 and fields[1:4] == ["FLOCK", "ADVISORY", "WRITE"] and fields[5] == identity:
                return os.readlink(Path("/proc") / fields[4] / "exe") in (APP, APP + "-fbdev")
    except OSError:
        pass
    return False


def coex(mode=None):
    blob = b"btc_mode\0" + (b"" if mode is None else struct.pack("<i", mode))
    request = RUN / "request"
    header = struct.pack("<5I", 262 if mode is None else 263,
                         64 if mode is None else len(blob), 20, int(mode is not None), 0)
    request.write_bytes(header + blob)
    reply = subprocess.check_output(["/usr/sbin/iw", "dev", "wlan0", "vendor", "recvbin",
                                     "0x001018", "0x1", str(request)], timeout=4)
    if mode is None:
        if reply[:4] != b"\x44\x00\x02\x00" or len(reply) < 68:
            raise RuntimeError("Invalid coexistence response")
        return struct.unpack_from("<i", reply, 4)[0]


def configure(controller, peer, timeout):
    libc = ctypes.CDLL(None, use_errno=True)
    with socket.socket(socket.AF_BLUETOOTH, socket.SOCK_RAW, socket.BTPROTO_HCI) as sock:
        addr = struct.pack("HHH", socket.AF_BLUETOOTH, 0xffff, 3)
        if libc.bind(sock.fileno(), addr, len(addr)):
            raise OSError(ctypes.get_errno(), "management bind")
        sock.settimeout(3)
        params = b"\x01\x00" + peer[::-1] + b"\x01" + struct.pack("<HHHH", 24, 40, 0, timeout)
        for opcode, payload in ((4, b""), (0x35, params)):
            sock.send(struct.pack("<HHH", opcode, 0, len(payload)) + payload)
            for _ in range(60):
                reply = sock.recv(4096)
                if reply[:4] != b"\x01\x00\x00\x00" or reply[6:8] != struct.pack("<H", opcode):
                    continue
                if len(reply) < 9 or reply[8]:
                    raise RuntimeError("Management request rejected")
                if opcode == 4 and reply[9:15] != controller[::-1]:
                    raise RuntimeError("Unexpected hci0 identity")
                break
            else:
                raise RuntimeError("Management reply missing")


def sync(controller, peer, enabled):
    if enabled and not ACTIVE.exists():
        original = coex()
        if original not in (0, 1):
            raise RuntimeError("Unsupported coexistence baseline")
        ACTIVE.write_text(str(original))
        configure(controller, peer, 500)
        if original == 0:
            coex(1)
        if coex() != 1:
            raise RuntimeError("Coexistence readback failed")
        print("Applied K10 profile", flush=True)
    elif not enabled and ACTIVE.exists():
        try:
            configure(controller, peer, 42)
        finally:
            if ACTIVE.read_text() == "0" and coex() == 1:
                coex(0)
                if coex() != 0:
                    raise RuntimeError("Coexistence restoration failed")
        ACTIVE.unlink()
        print("Restored K10 profile", flush=True)


if __name__ == "__main__":
    if Path("/proc/device-tree/model").read_bytes().rstrip(b"\0") != b"Raspberry Pi Compute Module 0 Rev 1.0":
        raise SystemExit("Unsupported board")
    controller, peer = (bytes.fromhex(x.replace(":", "")) for x in
                        Path("/etc/trailmate-k10-local.conf").read_text().split())
    if len(controller) != 6 or len(peer) != 6 or sys.argv[1:] not in (["restore"], ["sync"], ["check"]):
        raise SystemExit("Invalid parameters")
    if sys.argv[1] == "check":
        print("selected", selected(peer), "running", app_running(), "mode", coex())
    else:
        sync(controller, peer, sys.argv[1] == "sync" and selected(peer) and app_running())
