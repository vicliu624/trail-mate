"""Offline SD transactions. All paths derive from validated release identities."""
from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
import shutil
import struct
import tempfile
import time
import zlib

if __package__:
    from . import theme_bundle as b, theme_release as release
else:
    import theme_bundle as b
    import theme_release as release

STATE = struct.Struct("<4sBBBBI32s32sBBBB")
ZERO = bytes(32)
COMMITTED, PENDING = 0, 1


def checked(data):
    return len(data) >= 4 and data == b.with_crc(data[:-4])


def ascii_field(data):
    name, separator, padding = data.partition(b"\0")
    if not separator or any(padding):
        raise ValueError("Invalid fixed string")
    return name.decode("ascii")


def validated(root, *parts):
    for part in ("", *parts):
        root = root / part
        if b._is_link(root):
            raise ValueError("Unexpected link in theme storage")
    return root


@dataclass(frozen=True)
class Record:
    identity: str
    version: str
    archive: bytes
    raw: bytes

    @property
    def reference(self):
        """Must match Entry::reference. Excludes mutable catalog metadata."""
        return b.sha(self.raw[:168])

    @property
    def offered(self):
        return b.ENTRY.unpack(self.raw[:-4])[6] == b.OFFERED

    @classmethod
    def parse(cls, raw, profile):
        if len(raw) != 256 or not checked(raw):
            raise ValueError("Invalid TMIX entry")
        row = b.ENTRY.unpack(raw[:-4])
        identity, version = ascii_field(row[0]), ascii_field(row[1])
        release.validate_name(identity, version)
        if (row[2] == ZERO or row[5] != b.PROFILES.index(profile) + 1
                or row[6] not in (b.VERIFIED, b.OFFERED) or row[7] != 3 or row[8] not in (0, 1, 2)
                or (row[8] == 2 and row[5] not in release.design.PROFILE_IDS)
                or not 0 < row[9] <= 768 * 1024 or not 0 < row[10] <= b.ARCHIVE_LIMIT
                or row[11] != b.contract(profile) or not row[13]):
            raise ValueError("Incompatible installed release")
        return cls(identity, version, row[2], raw)

    @classmethod
    def create(cls, profile, identity, version, data, archive, generation, *, offered=False):
        return cls.parse(b.with_crc(b.ENTRY.pack(
            identity.encode(), version.encode(), b.sha(archive),
            b.sha(data["theme.tmb"]), b.sha(data["assets.index"]),
            b.PROFILES.index(profile) + 1, b.OFFERED if offered else b.VERIFIED, 3, release.api_minor(data),
            sum(map(len, data.values())), len(archive), b.contract(profile), 0,
            generation, identity[:23].encode(),
        )), profile)

    def root(self, card):
        return validated(card.packs, "themes", self.identity, "versions",
                         self.version + "-" + self.archive.hex()[:8])


def snapshot(capacity, records, generation):
    if len(records) > capacity or not 1 <= generation <= 0xffffffff:
        raise ValueError("Release capacity or generation exhausted")
    packed = b"".join(row.raw for row in records) + bytes((capacity-len(records))*256)
    return b.with_crc(b.TMIX.pack(b"TMIX", 2, 0, 256, capacity, len(records), 0,
                                 generation, zlib.crc32(packed))) + packed


def parse_index(raw, capacity, profile):
    if len(raw) != 32 + capacity * 256 or not checked(raw[:32]):
        raise ValueError("Invalid TMIX length or CRC")
    head = b.TMIX.unpack(raw[:28])
    count, generation = head[5], head[7]
    if (head[:5] != (b"TMIX", 2, 0, 256, capacity) or head[6] or not 1 <= generation <= 0xffffffff
            or count > capacity or any(raw[32+count*256:]) or zlib.crc32(raw[32:]) != head[8]):
        raise ValueError("Invalid TMIX header")
    rows = [Record.parse(raw[i:i+256], profile) for i in range(32, 32+256*count, 256)]
    if len({r.archive for r in rows}) != count or len({(r.identity, r.version) for r in rows}) != count:
        raise ValueError("Duplicate release")
    return generation, rows


def parse_state(raw, number):
    if len(raw) != STATE.size + 4 or not checked(raw):
        raise ValueError("Invalid TMTS length or CRC")
    magic, version, profile, mode, old_mode, gen, sha, old, phase, failures, code, reserved = STATE.unpack(raw[:-4])
    if ((magic, version, profile) != (b"TMTS", 2, number) or not gen or max(mode, old_mode) > 2
            or bool(mode) != (sha != ZERO) or bool(old_mode) != (old != ZERO)
            or phase > PENDING or reserved):
        raise ValueError("Invalid TMTS selection")
    return gen, (mode, sha, old_mode, old, phase, failures, code)


class Card:
    def __init__(self, sd, profile, repairing=None):
        self.profile = profile
        self.number = b.PROFILES.index(profile) + 1
        self.capacity = 16 if self.number >= 7 else 8
        self.packs = validated(sd, "trailmate", "packs")
        # The same card can move between incompatible radios and displays.
        # Never share selection, capacity or rollback slots across profiles.
        self.index = validated(self.packs, "index", profile)
        self.stage = validated(self.packs, ".staging")
        self.attributed = False
        allowed = {f"theme-{kind}.{s}" for s in "ab" for kind in ("index", "state")}
        if any(path.name not in allowed for path in b._metadata(self.index)):
            raise ValueError("Unknown card metadata")
        self.generation, self.slot, self.rows = self._read("index", [], repairing)
        self.serial, self.state_slot, state = self._read("state", (0, ZERO, 0, ZERO, 0, 0, 0))
        self.mode, self.current, self.previous_mode, self.previous, self.phase, self.failures, self.code = state

    def _read(self, kind, initial, repairing=None):
        valid = []
        torn = False
        for slot in "ab":
            path = validated(self.index, f"theme-{kind}.{slot}")
            if not path.exists():
                continue
            if not path.is_file() or path.stat().st_size > 32 + 256*self.capacity:
                raise ValueError("Unknown card metadata")
            raw = path.read_bytes()
            # A failed device flush can leave a valid higher generation.
            # The writer retires it with this marker, keeping the other slot.
            if raw == b"\0":
                torn |= kind == "index"
                continue
            try:
                gen, data = (parse_index(raw, self.capacity, self.profile) if kind == "index"
                             else parse_state(raw, self.number))
            except ValueError:
                # Never erase unidentifiable files during offline maintenance.
                if repairing is not None and len(raw) >= 136 and repairing.startswith(raw):
                    self.attributed = True
                    continue
                # Only treat a partial write as our own if another snapshot
                # survives and the partial file has an identifiable header.
                if kind == "index" and 32 <= len(raw) < 32+256*self.capacity and checked(raw[:32]):
                    head = b.TMIX.unpack(raw[:28])
                    if (head[:5] == (b"TMIX", 2, 0, 256, self.capacity)
                            and head[5] <= self.capacity and not head[6] and 0 < head[7] <= 0xffffffff):
                        torn = True
                        continue
                if kind == "state" and 12 <= len(raw) < STATE.size + 4:
                    if raw[:6] == b"TMTS" + bytes([2, self.number]) and max(raw[6:8]) <= 2:
                        torn = True
                        continue
                raise
            valid.append((gen, slot, data))
        if torn and not valid:
            raise ValueError("No complete card snapshot")
        if len(valid) == 2 and valid[0][0] == valid[1][0] and valid[0][2] != valid[1][2]:
            raise ValueError("Conflicting card generations")
        return max(valid) if valid else (0, "b", initial)

    def commit(self, kind, slot, raw):
        self.index.mkdir(parents=True, exist_ok=True)
        self.stage.mkdir(exist_ok=True)
        path = validated(self.index, f"theme-{kind}." + ("b" if slot == "a" else "a"))
        with tempfile.TemporaryDirectory(dir=self.stage) as temp:
            b._write_tree(Path(temp), {"next": raw})
            (Path(temp)/"next").replace(path)
        if path.read_bytes() != raw:
            raise OSError("Theme metadata read-back failed")
        return path.name[-1]

    def save_index(self, rows):
        raw = snapshot(self.capacity, rows, self.generation + 1)
        self.slot = self.commit("index", self.slot, raw)
        self.generation += 1
        self.rows = rows
        return raw

    def select(self, mode, digest=ZERO, *, forget=False):
        if self.serial == 0xffffffff or not 0 <= mode <= 2 or bool(mode) != (digest != ZERO):
            raise ValueError("Invalid selection or generation exhausted")
        if mode and not any(r.reference == digest and not r.offered for r in self.rows):
            raise ValueError("Cannot activate an uninstalled release")
        previous = (self.previous_mode, self.previous) if self.phase == PENDING else (self.mode, self.current)
        old_mode, old = (0, ZERO) if forget else previous
        phase = PENDING if mode else COMMITTED
        raw = b.with_crc(STATE.pack(b"TMTS", 2, self.number, mode, old_mode, self.serial+1,
                                    digest, old, phase, 0, 0, 0))
        self.state_slot = self.commit("state", self.state_slot, raw)
        self.serial += 1
        self.current, self.mode, self.previous, self.previous_mode = digest, mode, old, old_mode
        self.phase = phase

    def files(self, row, data):
        """Only canonical files attributed to this exact archive can be removed."""
        root = row.root(self)
        if not root.exists():
            return {}
        if not root.is_dir():
            raise ValueError("Invalid version node")
        pending, present = list(root.iterdir()), {}
        while pending:
            file = pending.pop()
            name = file.relative_to(root).as_posix()
            if b._is_link(file):
                raise ValueError("Unexpected link in installed release")
            if name == "assets" and file.is_dir():
                pending.extend(file.iterdir())
            elif (name in data and file.is_file() and file.stat().st_size == len(data[name])
                  and file.read_bytes() == data[name]):
                present[name] = file
            else:
                raise ValueError("Unattributed or modified file in installed release")
        return present

    def install(self, row, data, repair=False):
        old = next((item for item in self.rows if item.archive == row.archive), None)
        if old and old.reference != row.reference:
            raise ValueError("Installed identity or payload does not match archive")
        if old and not repair:
            if old.offered and not row.offered:
                if len(self.files(row, data)) != len(data):
                    raise ValueError("Incomplete offer. Repair it before installing.")
                return self.save_index([row if item == old else item for item in self.rows])
            raise ValueError("Already installed")
        if not old and any((r.identity, r.version) == (row.identity, row.version) for r in self.rows):
            raise ValueError("Publish a new version instead of replacing an existing release")
        if not old and len(self.rows) == self.capacity:
            raise ValueError("Index full. Remove an unused release first.")
        destination = row.root(self)
        if destination.exists() and not repair:
            raise ValueError("Unindexed payload. Verify and repair it first.")
        present = self.files(row, data)
        if destination.exists() and not old and not self.attributed and len(present) != len(data):
            raise ValueError("Incomplete unindexed release")
        missing = {k: v for k, v in data.items() if k not in present}
        self.stage.mkdir(exist_ok=True, parents=True)
        if shutil.disk_usage(self.stage).free < sum(len(v) for v in missing.values()) + 256*1024:
            raise ValueError("Not enough free space. Keep active and previous versions.")
        if missing:
            with tempfile.TemporaryDirectory(dir=self.stage) as temp:
                source = Path(temp)/"payload"
                b._write_tree(source, missing)
                if destination.exists():
                    for name in missing:
                        target = destination / name
                        target.parent.mkdir(parents=True, exist_ok=True)
                        (source/name).rename(target)
                else:
                    destination.parent.mkdir(parents=True, exist_ok=True)
                    # A transient open handle on a newly written file can
                    # prevent Windows from publishing the whole directory.
                    # Keep the atomic rename and never replace a competing release.
                    for delay in (0.025, 0.05, 0.1, 0.2, None):
                        try:
                            source.rename(destination)
                            break
                        except PermissionError as exc:
                            if (delay is None or getattr(exc, "winerror", None) not in (5, 32)
                                    or destination.exists() or b._is_link(destination)):
                                raise
                            time.sleep(delay)
        if len(self.files(row, data)) != len(data):
            raise OSError("Incomplete installed payload")
        if old:
            return snapshot(self.capacity, self.rows, self.generation)
        return self.save_index(self.rows + [row])

    def remove(self, row, data):
        present = self.files(row, data)
        if not any(item.reference == row.reference for item in self.rows):
            raise ValueError("Release is not installed")
        if self.previous == row.reference and self.current != row.reference:
            raise ValueError("Previous release retained for rollback")
        if self.current == row.reference:
            self.select(0, forget=True)
        # Retain a verifiable index until the final delete, so interrupted
        # cleanup can be resumed with the same signed archive.
        root = row.root(self)
        for file in present.values():
            file.unlink()
        if (root/"assets").exists():
            (root/"assets").rmdir()
        if root.exists():
            root.rmdir()
        self.save_index([r for r in self.rows if r.archive != row.archive])
        # Both slots must forget a removed release before reporting success.
        self.save_index(self.rows)


def operate(sd, profile, data, raw, operation, identity, version):
    number = b.PROFILES.index(profile) + 1
    proof = None
    if operation == "repair":
        row = Record.create(profile, identity, version, data, raw, 1)
        proof = snapshot(16 if number >= 7 else 8, [row], 1)
    card = Card(sd, profile, proof)
    row = Record.create(profile, identity, version, data, raw, card.generation+1, offered=operation == "offer")
    if operation in ("offer", "install", "repair", "update"):
        if operation == "update":
            older = [r for r in card.rows if r.identity == identity and not r.offered]
            if not older or any(tuple(map(int, r.version.split("."))) >= tuple(map(int, version.split("."))) for r in older):
                raise ValueError("Expected a newer version of an installed theme")
        return card.install(row, data, operation == "repair")
    if operation == "uninstall":
        return card.remove(row, data)
    if len(card.files(row, data)) != len(data):
        raise ValueError("Release not present or incomplete")
    if operation in ("activate", "activate-grid"):
        return card.select(1 if operation == "activate" else 2, row.reference)
    if operation == "rollback" and card.previous == row.reference:
        return card.select(card.previous_mode, row.reference)
    raise ValueError("Unknown operation or wrong previous release")
