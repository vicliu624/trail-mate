"""Build and verify independently installable, data-only SD theme releases.

The device verifies an Ed25519 receipt covering the four payload roots. The
asset index authenticates each image. The host additionally verifies the
complete canonical archive and manifest before touching the card.
"""
from __future__ import annotations

import io
import json
from pathlib import Path
import re
import struct
import zipfile
import zlib

if __package__:
    from . import theme_bundle as b, theme_profiles as profiles, theme_assets as assets
    from . import theme_design as design, theme_native as native
else:
    import theme_bundle as b
    import theme_profiles as profiles
    import theme_assets as assets
    import theme_design as design
    import theme_native as native

AUTH = struct.Struct("<4sHH48s24s32s4I128s")
RECEIPT = "release.bin"
IDENTITY = re.compile(r"[a-z][a-z0-9]*(?:[.-][a-z0-9]+)*")
SEMVER = re.compile(r"(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)")


def validate_name(identity, version):
    if (not isinstance(identity, str) or not isinstance(version, str)
            or len(identity) > 47 or len(version) > 23 or not IDENTITY.fullmatch(identity)
            or identity.startswith("builtin.") or not SEMVER.fullmatch(version)
            or identity.split(".")[0] in {"con", "prn", "aux", "nul", "clock$"}
            or re.match(r"(?:com|lpt)[1-9](?:\.|$)", identity)):
        raise ValueError("Invalid external theme ID or version")


def metadata(profile, identity, version, appearance="console", *, minor=None):
    validate_name(identity, version)
    if minor is None:
        minor = int(appearance != "console")
    if minor not in {"console": (0,), "native": (1,), "custom": (1, 2)}.get(appearance, ()):
        raise ValueError("Theme API and appearance mismatch")
    api = f"3.{minor}"
    common = (f"target_profile_id={profile}\ntheme_api={api}\ncapability_contract=3.0\n"
              f"contract_sha256={b.contract(profile).hex()}\n")
    package = (f"kind=package\nid={identity}\nsource_theme_id={identity}\nversion={version}\n"
               f"package_type=theme-bundle\n{common}coverage=full\n")
    theme = (f"kind=theme\nid={identity}\n{common}engine=lvgl-v9\n"
             f"layout_binary=theme.tmb\nasset_index=assets.index\ndefault_variant={appearance}\n")
    return {"package.ini": package.encode("ascii"), "theme.ini": theme.encode("ascii")}


def validate_layout(profile, raw):
    sdk = profiles.layout
    number = profiles.PROFILES.index(profile) + 1
    routes = sdk.registry(number)
    end = sdk.HEADER_SIZE + len(routes) * sdk.DIRECTORY.size
    if (not end <= len(raw) <= 16384 or raw[:4] != b"TMTB"
            or raw[5] != number or raw[7] != int(number in (5, 6))
            or raw[38:44] != struct.pack("<BBHH", len(routes), 12, 80, len(raw))
            or raw[44:76] != sdk.CONTRACT or raw[:80] != b.with_crc(raw[:76])):
        raise ValueError("Invalid layout header")
    modes = sdk.dashboard_modes(raw)
    if raw[4] == 2 and raw[6] == 1 and len(raw) == end:
        appearance = "console"
    elif raw[4] == design.VERSION and raw[6] == 0 and len(raw) == end:
        appearance = "native"
    elif raw[4] == design.required_version(modes, raw) and raw[6] == 1:
        design.validate(number, raw[8:38], raw[end:], modes)
        appearance = "custom"
    else:
        raise ValueError("Invalid layout appearance or version")
    # Check contrast and binary ink with the same policy used by the compiler.
    colors = {key: "#" + raw[8+3*i:11+3*i].hex() for i, key in enumerate(profiles.TOKENS)}
    profiles.validate_colors(colors, number in (5, 6))
    for route, entry in zip(routes, sdk.DIRECTORY.iter_unpack(raw[80:end]), strict=True):
        uid, count, tag, primary, alternate = entry
        if (uid != route["id"] or count != len(sdk.slots(route))
                or tag != int.from_bytes(sdk.wire_hash(route)[:2], "big")):
            raise ValueError("Route directory mismatch")
        for value in (primary, alternate):
            if value == bytes(4):
                continue
            width, height, gap, flags = value
            kind = route["kind"]
            if kind == "Grid":
                sdk.dashboard(number, width, height, gap, flags, custom=appearance == "custom")
                continue
            elif (kind != "Fixed" and flags & 1 and flags <= (7 if kind in ("Actions", "Editor") else 3)
                  and 1 <= width <= (4 if height and route["route"] in sdk.CHOICE_LAYOUTS
                                     else 2 if kind == "Actions" else 1) and gap <= 8
                  and height <= len(sdk.interaction_options(number, route, custom=appearance == "custom"))):
                continue
            raise ValueError("Invalid layout operands for " + route["route"])
    return appearance


def asset_index(data):
    records = bytearray()
    for i, name in enumerate(assets.ASSET_NAMES, 1):
        # Geometry is part of the SDK and cannot be set by the archive.
        w, h = assets.SD_GEOMETRY[i - 1]
        blob = data[f"assets/{i}.bin"]
        if len(blob) != 12 + 3*w*h or blob[:12] != assets._header(w, h) or len(blob) > 16384:
            raise ValueError(f"Unsupported image geometry for {name}")
        records += assets._record(i, w, h, blob)
    return assets.INDEX.pack(*assets.INDEX_FIELDS, zlib.crc32(records)) + records


def api_minor(data):
    # Both the mutable catalog and the signed receipt declare the required reader.
    version = data["theme.tmb"][4]
    if version not in (2, design.VERSION, design.INPUT_VERSION):
        raise ValueError("Unsupported presentation format")
    return version - 2


def receipt(profile, identity, version, data):
    return AUTH.pack(b"TMRA", 1 + api_minor(data), b.PROFILES.index(profile) + 1,
                     identity.encode("ascii"), version.encode("ascii"), b.contract(profile),
                     *(len(data[n]) for n in b.CORE), b"".join(b.sha(data[n]) for n in b.CORE))


def package(data, profile, identity, version, key):
    data = dict(data)
    appearance = validate_layout(profile, data["theme.tmb"])
    data.update(metadata(profile, identity, version, appearance, minor=api_minor(data)))
    index = native.asset_index if appearance == "native" else asset_index
    if index(data) != data["assets.index"]:
        raise ValueError("Asset index mismatch")
    proof = receipt(profile, identity, version, data)
    data[RECEIPT] = proof + key.sign(proof)
    members = b._members(data, identity)
    members[b.SIGNATURE] = key.sign(members[b.MANIFEST])
    return data, b._zip(members)


def png_asset(path, width, height):
    from PIL import Image
    with Image.open(path, formats=["PNG"]) as image:
        if image.size != (width, height) or getattr(image, "is_animated", False):
            raise ValueError(f"{path.name} requires one {width}x{height} frame")
        rgba = image.convert("RGBA").tobytes()
    rgb = bytearray()
    for i in range(0, len(rgba), 4):
        r, g, b = rgba[i:i + 3]
        rgb.extend(((r >> 3 << 11) | (g >> 2 << 5) | (b >> 3)).to_bytes(2, "little"))
    return assets._header(width, height) + rgb + rgba[3::4]


def read_png_set(directory, appearance):
    """Convert one flat source directory without mixing compiled and editable art."""
    if b._is_link(directory) or not directory.is_dir():
        raise ValueError("Invalid asset directory")
    sizes = {str(i): size for i, size in enumerate(assets.SD_GEOMETRY, 1)}
    if appearance == "native":
        sizes["18"] = (native.WIDTH, native.HEIGHT)
    if appearance == "custom":
        sizes["hero"] = (64, 64)
    result = {}
    for path in sorted(directory.iterdir()):
        if (not path.is_file() or b._is_link(path) or path.suffix != ".png"
                or path.stem not in sizes):
            raise ValueError(f"Unexpected PNG asset {path.name}")
        result[path.stem + ".bin"] = png_asset(path, *sizes[path.stem])
    if not result:
        raise ValueError("No PNGs found")
    return result


def pack_source(path, profile, key, destination, images=None):
    source = json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=profiles.unique)
    identity, version = source["theme"], source["version"]
    validate_name(identity, version)
    original = source.get("appearance") == "native"
    data = dict(native.assets() if original else b._assets(True))
    hero = None
    if images:
        if b._is_link(images) or not images.is_dir():
            raise ValueError("Invalid asset directory")
        whole_logo = extra_tile = False
        files = list(images.iterdir())
        converted = (read_png_set(images, source.get("appearance", "console"))
                     if any(p.suffix == ".png" for p in files) else {})
        for file in files:
            if b._is_link(file) or not file.is_file():
                raise ValueError("Invalid image file")
            name = file.stem + ".bin" if converted else file.name
            target = "assets/" + name
            size = len(converted[name]) if converted else file.stat().st_size
            if name == "hero.bin" and size == design.HERO_BYTES:
                hero = converted[name] if converted else file.read_bytes()
            elif original and name == "18.bin" and size == native.FULL_BYTES:
                whole_logo = True
                native.set_logo(data, converted[name] if converted else file.read_bytes())
            elif target in data and size == len(data[target]):
                extra_tile |= target in native.EXTRA
                data[target] = converted[name] if converted else file.read_bytes()
            else:
                raise ValueError("Unknown or oversized asset")
        if whole_logo and extra_tile:
            raise ValueError("Cannot mix a full native logo and separate tiles")
        data["assets.index"] = native.asset_index(data) if original else asset_index(data)
    data["theme.tmb"] = profiles.compile_profile(profile, True, source, external=True, hero=hero)
    _, raw = package(data, profile, identity, version, key)
    name = f"{identity}-{version}-{profile}.tmt"
    b._write_tree(destination, {name: raw})
    return destination / name


def load(archive: Path, profile: str, key):
    with archive.open("rb") as stream:
        raw = stream.read(b.ARCHIVE_LIMIT + 1)
    if not raw or len(raw) > b.ARCHIVE_LIMIT:
        raise ValueError("Archive size limit")
    try:
        with zipfile.ZipFile(io.BytesIO(raw), "r") as z:
            entries = z.infolist()
            names = [item.filename for item in entries]
            count = len(b.CORE) + len(assets.ASSET_NAMES) + 3
            if (len(names) not in (count, count + len(native.EXTRA))
                    or sorted(set(names)) != names or "package.ini" not in names
                    or b.SIGNATURE not in names or b.MANIFEST not in names):
                raise ValueError("Invalid archive directory")
            for item in entries:
                if (item.compress_type != zipfile.ZIP_STORED or item.flag_bits
                        or item.file_size != item.compress_size or item.file_size > 16384
                        or item.external_attr != 0o100644 << 16 or item.extra):
                    raise ValueError("Unsupported ZIP entry")
            members = {item.filename: z.read(item) for item in entries}
    except (zipfile.BadZipFile, NotImplementedError, RuntimeError, EOFError) as error:
        raise ValueError("Invalid ZIP") from error
    if raw != b._zip(members):
        raise ValueError("Noncanonical archive")
    signature = members.pop(b.SIGNATURE)
    manifest = members.pop(b.MANIFEST)
    if manifest != b.manifest(members):
        raise ValueError("Manifest mismatch")
    b._check_signature(key, signature, manifest)
    fields = members["package.ini"].decode("ascii").splitlines()
    if len(fields) < 4:
        raise ValueError("Incomplete package metadata")
    identity, version = fields[1].removeprefix("id="), fields[3].removeprefix("version=")
    validate_name(identity, version)
    prefix = "payload/themes/" + identity + "/"
    appearance = validate_layout(profile, members.get(prefix + "theme.tmb", b""))
    required = set(b.CORE[1:]) | {RECEIPT} | {f"assets/{i}.bin" for i in range(1, 41)}
    if appearance == "native":
        required.update(native.EXTRA)
    if set(members) != {"package.ini"} | {prefix+n for n in required}:
        raise ValueError("Unknown or missing archive members")
    data = {"package.ini": members["package.ini"], **{n: members[prefix+n] for n in required}}
    expected = metadata(profile, identity, version, appearance, minor=api_minor(data))
    if any(data[n] != value for n, value in expected.items()):
        raise ValueError("Contract or identity mismatch")
    index = native.asset_index if appearance == "native" else asset_index
    if index(data) != data["assets.index"]:
        raise ValueError("Invalid asset index")
    proof = receipt(profile, identity, version, data)
    if len(data[RECEIPT]) != 320 or data[RECEIPT][:256] != proof:
        raise ValueError("Invalid release receipt")
    b._check_signature(key, data[RECEIPT][256:], proof)
    return identity, version, data, raw
