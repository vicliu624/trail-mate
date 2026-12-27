"""Compile Trail Mate RGB565A8 maps and round-trip a factory FFat image on the host."""

from __future__ import annotations

import argparse
import hashlib
import os
import re
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SOURCES = ROOT / "modules/ui_shared/src/ui/assets"
FACTORY_THEME = Path("trailmate/factory/themes/builtin.default")
FFAT_SIZE = 0x3E0000

# Stable IDs 1..40 follow the LVGL symbols. Do not sort or renumber this table.
ASSET_NAMES = (
    "agenda", "alert", "aprs", "AreaCleared", "BaseCamp", "ble_topbar",
    "calc", "Chat", "contact", "ext", "fm_radio_icon", "fsk_mod_topbar",
    "geocaching", "GoodFind", "gps_icon", "gps_topbar", "img_usb", "logo",
    "lora_mod_topbar", "message_topbar", "music", "nomad", "oneseg_tv_icon",
    "radar", "rally", "rf", "room_24px", "route_topbar", "Satellite",
    "Setting", "shutdown", "sos", "sstv", "team_icon", "team_topbar",
    "tracker_icon", "tracker_topbar", "walkie_monitor_topbar", "walkie_talkie",
    "wifi_topbar",
)
SOURCE_STEMS = {
    "gps_icon": "gps",
    "team_icon": "team",
    "tracker_icon": "tracker",
    "room_24px": "room-24px",
}
IMAGE = struct.Struct("<BBHHHHH")
INDEX = struct.Struct("<4sHHHHI")
RECORD = struct.Struct("<HHHHII32s")
INDEX_FIELDS = (b"TMAI", 1, INDEX.size, RECORD.size, len(ASSET_NAMES))
PACK = struct.Struct("<4sHH41I")
PACK_LIMIT = 96 * 1024
LOGO_ID = 18

# The installer must work without the firmware's original icon sources.
# One immutable SD geometry per asset, checked against TMAI on SDK export.
SD_GEOMETRY = (
    (64, 64), (32, 32), (64, 64), (48, 41), (48, 48), (24, 24), (64, 64), (64, 64),
    (64, 64), (64, 64), (64, 64), (34, 24), (64, 64), (48, 48), (64, 64), (24, 24),
    (64, 64), (90, 59), (40, 24), (24, 24), (64, 64), (64, 64), (64, 64), (64, 64),
    (48, 48), (64, 64), (24, 24), (24, 24), (64, 64), (64, 64), (64, 64), (48, 48),
    (64, 64), (64, 64), (24, 24), (64, 64), (24, 24), (24, 24), (64, 64), (24, 24),
)


def _pack_stream(raw: bytes) -> bytes:
    """LZ with an 8-bit distance and literal runs. No dictionary on the device."""
    output = bytearray()
    literal = bytearray()

    def flush():
        if literal:
            output.append(len(literal) - 1)
            output.extend(literal)
            literal.clear()

    i = 0
    while i < len(raw):
        # Take the longest match in the previous 256 bytes. Overlap is valid.
        limit = min(385, len(raw) - i)
        length = 2
        while length < limit:
            match = raw.rfind(raw[i:i + length + 1], max(i - 256, 0), i + length)
            if match < 0:
                break
            distance = i - match
            while length < limit and raw[i + length] == raw[match + length]:
                length += 1
        if length >= 3:
            flush()
            output.extend((128 + min(length - 3, 127), distance - 1))
            if length >= 130:
                output.append(length - 130)
            i += length
        else:
            literal.append(raw[i])
            i += 1
            if len(literal) == 128:
                flush()
    flush()
    return bytes(output)


def _unpack_stream(data: bytes, limit: int) -> bytes:
    output = bytearray()
    cursor = 0
    while cursor < len(data):
        tag = data[cursor]
        cursor += 1
        if tag < 128:
            count = tag + 1
            if cursor + count > len(data) or count > limit - len(output):
                raise ValueError("Invalid literal run")
            output.extend(data[cursor:cursor + count])
            cursor += count
        else:
            if cursor + (tag == 255) >= len(data):
                raise ValueError("Missing match operands")
            distance = data[cursor] + 1
            cursor += 1
            count = tag - 128 + 3
            if tag == 255:
                count += data[cursor]
                cursor += 1
            if distance > len(output) or count > limit - len(output):
                raise ValueError("Invalid match extent")
            for _ in range(count):
                output.append(output[-distance])
    if len(output) != limit:
        raise ValueError("Truncated pixel stream")
    return bytes(output)


def _pack_image(key: int, w: int, h: int, raw: bytes) -> bytes:
    if key != LOGO_ID:
        return raw[:IMAGE.size] + _pack_stream(raw[IMAGE.size:])
    # The large native logo is streamed by plane and row. The 16-bit
    # offsets are relative to the start of the compressed row data.
    rows = bytearray()
    offsets = [0]
    pos = IMAGE.size
    for stride in (2 * w, w):
        for _ in range(h):
            rows.extend(_pack_stream(raw[pos:pos + stride]))
            offsets.append(len(rows))
            pos += stride
    if len(rows) > 65535:
        raise ValueError("Logo row table overflow")
    return raw[:IMAGE.size] + struct.pack(f"<{len(offsets)}H", *offsets) + rows


def unpack_factory(packed: bytes) -> list[bytes]:
    """Decode all logical LVGL files on the host, preserving raw TMAI identities."""
    if not PACK.size < len(packed) <= PACK_LIMIT:
        raise ValueError("Invalid factory pack length")
    magic, version, count, *offsets = PACK.unpack_from(packed)
    if ((magic, version, count) != (b"TMAP", 1, 40) or offsets[0] != PACK.size
            or offsets[-1] != len(packed)
            or any(b - a <= IMAGE.size for a, b in zip(offsets, offsets[1:]))):
        raise ValueError("Invalid factory image directory")
    images = []
    for key, (a, b) in enumerate(zip(offsets, offsets[1:]), 1):
        header = packed[a:a + IMAGE.size]
        _, _, _, w, h, _, _ = IMAGE.unpack(header)
        if not 1 <= w <= 243 or not 1 <= h <= 160 or header != _header(w, h):
            raise ValueError("Invalid packed image header")
        stream = packed[a + IMAGE.size:b]
        if key == LOGO_ID:
            size = 2 * (2 * h + 1)
            if (w, h) != (243, 160) or len(stream) <= size:
                raise ValueError("Invalid packed logo")
            table = struct.unpack_from(f"<{2 * h + 1}H", stream)
            if table[0] or table[-1] != len(stream) - size:
                raise ValueError("Invalid logo directory")
            pixels = b"".join(
                _unpack_stream(stream[size + lo:size + hi], 2 * w if row < h else w)
                for row, (lo, hi) in enumerate(zip(table, table[1:]))
            )
        else:
            if w > 64 or h > 64:
                raise ValueError("Oversized packed icon")
            pixels = _unpack_stream(stream, 3 * w * h)
        images.append(header + pixels)
    return images


def _source(name: str) -> tuple[int, int, bytes]:
    path = SOURCES / (SOURCE_STEMS.get(name, name) + ".c")
    source = path.read_text(encoding="utf-8")
    descriptor = re.search(rf"lv_image_dsc_t\s+{name}\s*=\s*\{{([^}}]+)\}}", source)
    if not descriptor:
        raise ValueError(f"Missing LVGL descriptor for {name}")
    fields = dict(re.findall(r"\.(?:header\.)?(\w+)\s*=\s*(\w+)", descriptor[1]))
    width, height = int(fields["w"]), int(fields["h"])
    if (fields["magic"] != "LV_IMAGE_HEADER_MAGIC" or fields["cf"] != "LV_COLOR_FORMAT_RGB565A8"
            or fields["flags"] != "0" or int(fields["stride"]) != width * 2
            or not (0 < width <= 243 and 0 < height <= 160)):
        raise ValueError(f"Unsupported image descriptor in {path}")
    array = re.search(rf"uint8_t\s+{fields['data']}\[\]\s*=\s*\{{([^}}]*)\}}", source)
    if not array:
        raise ValueError(f"Missing pixel map in {path}")
    values = array[1].rstrip().removesuffix(",").split(",")
    pixels = bytes(int(value.strip(), 0) for value in values)
    expected = 3 * width * height
    # The original aprs.c declares 64x64 and has an unused 384-byte tail.
    # Match LVGL's visible area only for this exact legacy source.
    if (name == "aprs" and (width, height) == (64, 64)
            and hashlib.sha256(pixels).hexdigest()
            == "03889aeaf5bb20899d42860944adface93d666b9d6d861734a49647fe436d51f"):
        pixels = pixels[:expected]
    if len(pixels) != expected:
        raise ValueError(f"Unexpected pixel count in {path}")
    return width, height, pixels


def _phosphor(pixels: bytes, width: int, height: int) -> bytes:
    """Quantize ink and preserve the original coverage, including thin strokes."""
    count = width * height
    alpha = pixels[2 * count:]
    # Use integer luma on the original RGB565 planes. Dark ink becomes bright
    # phosphor. A simple edge highlight keeps light silhouettes legible too.
    luma = [
        (77 * (rgb >> 11) * 8 + 150 * ((rgb >> 5) & 63) * 4 + 29 * (rgb & 31) * 8) >> 8
        for (rgb,) in struct.iter_unpack("<H", pixels[:2 * count])
    ]
    palette = (0x0165, 0x02E8, 0x04ED, 0x2F54, 0x9FFB)
    result = bytearray(pixels)
    for i, brightness in enumerate(luma):
        if alpha[i] == 0:
            color = 0
        else:
            x = i % width
            edge = (x == 0 or x == width - 1 or i < width or i >= count - width
                    or min(alpha[i-1], alpha[i+1], alpha[i-width], alpha[i+width]) < 48)
            level = 4 - min(4, brightness // 52)
            if edge:
                level = max(3, level)
            elif level > 1 and (i // width) % 3 == 2:
                level -= 1
            color = palette[level]
        struct.pack_into("<H", result, i * 2, color)
    return bytes(result)


def _header(width: int, height: int) -> bytes:
    return IMAGE.pack(0x19, 0x14, 0, width, height, 2 * width, 0)


def _term_logo(w: int, h: int, pixels: bytes) -> bytes:
    # Downsample the two planes separately to fit the 16 KiB SD asset cap.
    indices = [(y * h // 59) * w + x * w // 90 for y in range(59) for x in range(90)]
    rgb = b"".join(pixels[i * 2:i * 2 + 2] for i in indices)
    return rgb + bytes(pixels[w * h * 2 + i] for i in indices)


def _record(key: int, width: int, height: int, data: bytes) -> bytes:
    return RECORD.pack(key, width, height, 2 * width, len(data),
                       zlib.crc32(data), hashlib.sha256(data).digest())


def _asset_files(directory: Path) -> list[Path]:
    folder = directory / "assets"
    paths = [folder / f"{key}.bin" for key in range(1, len(ASSET_NAMES) + 1)]
    if folder.is_symlink() or (directory / "assets.index").is_symlink():
        raise ValueError("Asset paths must not be links")
    if folder.exists():
        names = {path.name for path in paths}
        for path in folder.iterdir():
            if path.is_symlink() or not path.is_file() or path.name not in names:
                raise ValueError(f"Unexpected asset path: {path}")
    return paths


def export_assets(directory: Path, term: bool) -> None:
    paths = _asset_files(directory)
    blob = directory / "assets.bin"
    if blob.is_symlink() or (blob.exists() if term else (directory / "assets").exists()):
        raise ValueError("Conflicting asset storage format")
    directory.mkdir(parents=True, exist_ok=True)
    if term:
        (directory / "assets").mkdir(exist_ok=True)
    packed = bytearray()
    offsets = [PACK.size]
    records = bytearray()
    for key, (name, path) in enumerate(zip(ASSET_NAMES, paths), 1):
        w, h, pixels = _source(name)
        if term and name == "logo":
            w, h, pixels = 90, 59, _term_logo(w, h, pixels)
        data = _header(w, h) + (_phosphor(pixels, w, h) if term else pixels)
        if term:
            path.write_bytes(data)
        else:
            packed.extend(_pack_image(key, w, h, data))
            offsets.append(PACK.size + len(packed))
        records.extend(_record(key, w, h, data))
    if not term:
        if offsets[-1] > PACK_LIMIT:
            raise ValueError("Factory image budget exceeded")
        blob.write_bytes(PACK.pack(b"TMAP", 1, 40, *offsets) + packed)
    header = INDEX.pack(*INDEX_FIELDS, zlib.crc32(records))
    (directory / "assets.index").write_bytes(header + records)


def verify_assets(directory: Path, term: bool | None = None) -> None:
    index = directory / "assets.index"
    paths = _asset_files(directory)
    if index.stat().st_size != INDEX.size + len(paths) * RECORD.size:
        raise ValueError("Invalid asset index length")
    raw = index.read_bytes()
    records = raw[INDEX.size:]
    if raw[:INDEX.size] != INDEX.pack(*INDEX_FIELDS, zlib.crc32(records)):
        raise ValueError("Invalid asset index header or checksum")
    blob = directory / "assets.bin"
    factory = blob.is_file()
    if (blob.is_symlink() or (blob.exists() and not factory) or (term is not None and term == factory)
            or (factory and (directory / "assets").exists())):
        raise ValueError("Unexpected asset storage format")
    if factory and blob.stat().st_size > PACK_LIMIT:
        raise ValueError("Oversized factory pack")
    packed = blob.read_bytes() if factory else b""
    decoded = unpack_factory(packed) if factory else None
    cursor = PACK.size
    for i, (name, path) in enumerate(zip(ASSET_NAMES, paths)):
        w, h, _ = _source(name)
        if name == "logo" and not factory:
            w, h = 90, 59
        if decoded is not None:
            data = decoded[i]
            # Equivalent backreferences can yield identical raw hashes. Only
            # the deterministic encoder's byte stream is valid for signing.
            canonical = _pack_image(i + 1, w, h, data)
            if not packed.startswith(canonical, cursor):
                raise ValueError(f"Noncanonical encoding for asset {name}")
            cursor += len(canonical)
        else:
            if not path.is_file() or path.stat().st_size != IMAGE.size + 3 * w * h:
                raise ValueError(f"Missing or invalid length for asset {name}")
            data = path.read_bytes()
        record = records[i * RECORD.size:(i + 1) * RECORD.size]
        if data[:IMAGE.size] != _header(w, h) or _record(i + 1, w, h, data) != record:
            raise ValueError(f"Invalid descriptor or digest: {name}")
    if factory and cursor != len(packed):
        raise ValueError("Unconsumed factory asset bytes")


def _tree(root: Path) -> dict[str, bytes]:
    result = {}
    for path in root.rglob("*"):
        if path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction()):
            raise ValueError(f"Unexpected link: {path}")
        if not re.fullmatch(r"[A-Za-z0-9_.-]+", path.name) or path.name.endswith("."):
            raise ValueError(f"Unsupported factory filename: {path}")
        key = path.relative_to(root).as_posix().casefold()
        if key in result:
            raise ValueError(f"Duplicate FAT path: {path}")
        if path.is_dir():
            result[key] = b""
        elif path.is_file() and path.stat().st_size <= FFAT_SIZE:
            result[key] = hashlib.sha256(path.read_bytes()).digest()
        else:
            raise ValueError(f"Invalid factory file: {path}")
    return result


def build_ffat_image(root: Path, output: Path, idf_path: Path) -> None:
    """Use ESP-IDF's tools on an assembled staging tree. No flashing or mounting."""
    root = root.resolve(strict=True)
    if output.resolve().is_relative_to(root):
        raise ValueError("Image output must be outside the factory staging tree")
    tools = idf_path.resolve() / "components/fatfs"
    expected = _tree(root)
    verify_assets(root / FACTORY_THEME, False)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        work = Path(tmp).resolve()
        image = work / "factory.bin"
        subprocess.run([
            sys.executable, "-B", str(tools / "wl_fatfsgen.py"), str(root),
            "--partition_size", str(FFAT_SIZE), "--sector_size", "4096", "--fat_count", "2",
            "--long_name_support", "--use_default_datetime", "--output_file", str(image),
        ], check=True, cwd=work)
        if image.stat().st_size != FFAT_SIZE:
            raise ValueError("Factory image does not match the FFat partition")
        # Only parse images produced in this invocation from the vetted tree.
        subprocess.run([
            sys.executable, "-B", str(tools / "fatfsparse.py"), str(image),
            "--wl-layer", "enabled", "--long-name-support",
        ], check=True, cwd=work)
        volumes = [path for path in work.iterdir() if path.is_dir()]
        if len(volumes) != 1 or _tree(volumes[0]) != expected:
            raise ValueError("Factory image round-trip mismatch")
        image.replace(output)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    export = commands.add_parser("export")
    export.add_argument("directory", type=Path)
    export.add_argument("--term", action="store_true")
    commands.add_parser("verify").add_argument("directory", type=Path)
    ffat = commands.add_parser("build-ffat-image")
    ffat.add_argument("--root", type=Path, required=True)
    ffat.add_argument("--out", type=Path, required=True)
    ffat.add_argument("--idf-path", type=Path, default=os.getenv("IDF_PATH"),
                      required=not os.getenv("IDF_PATH"))
    args = parser.parse_args()
    if args.command == "export":
        export_assets(args.directory, args.term)
        verify_assets(args.directory)
    elif args.command == "verify":
        verify_assets(args.directory)
    else:
        build_ffat_image(args.root, args.out, args.idf_path)


if __name__ == "__main__":
    main()
