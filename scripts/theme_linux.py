"""Compile and verify signed, data-only Trail Mate Linux theme extensions."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import struct

if __package__:
    from . import theme_assets as assets, theme_bundle as bundle, theme_profiles as profiles
    from . import theme_release as release
else:
    import theme_assets as assets
    import theme_bundle as bundle
    import theme_profiles as profiles
    import theme_release as release


# Only the signed outer ID selects a Linux device. The inner profile describes
# an existing TMTB route table, layout bounds and input vocabulary.
TARGETS = {
    "linux_t_display_cm0": (1, "p4_tft_touch"),
    "linux_uconsole": (2, "p4_tft_touch"),
    "linux_cardputer_zero": (3, "tdeck_full"),
}
HEADER = struct.Struct("<4sBBH48s16s")
SIGNATURE_BYTES = 64
MAX_LAYOUT = 16384
ART_BYTES = sum(assets.IMAGE.size + 3 * w * h for w, h in assets.SD_GEOMETRY)


def linux_identity(identity: str, version: str) -> None:
    if (not isinstance(identity, str) or not isinstance(version, str)
            or len(identity) > 47 or len(version) > 15 or identity.startswith("builtin.")
            or not release.IDENTITY.fullmatch(identity) or not release.SEMVER.fullmatch(version)):
        raise ValueError("Invalid Linux extension ID or version")


def linux_header(profile: str, identity: str, version: str, size: int) -> bytes:
    if profile not in TARGETS or not profiles.layout.HEADER_SIZE <= size <= MAX_LAYOUT:
        raise ValueError("Invalid Linux target or TMTB length")
    linux_identity(identity, version)
    return HEADER.pack(b"TMLX", 1, TARGETS[profile][0], size, identity.encode(), version.encode())


def linux_art(appearance: str, images: Path | None) -> tuple[bytes, bytes | None]:
    """Use the same fixed-size slots on every target, including logo 18."""
    if images is not None:
        # Native SD archives tile a full-size logo. Linux always uses the
        # regular 90x59 logo in the same signed stream as the other 39 icons.
        data = release.read_png_set(images, "custom" if appearance == "custom" else "console")
        hero = data.pop("hero.bin", None)
        if len(data) != len(assets.ASSET_NAMES):
            raise ValueError("A Linux icon set requires all 40 PNGs")
        return b"".join(data[f"{i}.bin"] for i in range(1, len(data) + 1)), hero
    if appearance == "console":
        data = dict(bundle._assets(True))
        return b"".join(data[f"assets/{i}.bin"] for i in range(1, len(assets.ASSET_NAMES) + 1)), None
    if appearance == "native":
        output = bytearray()
        for i, name in enumerate(assets.ASSET_NAMES, 1):
            w, h, pixels = assets._source(name)
            if i == assets.LOGO_ID:
                pixels = assets._term_logo(w, h, pixels)
                w, h = assets.SD_GEOMETRY[i - 1]
            output.extend(assets._header(w, h) + pixels)
        return bytes(output), None
    raise ValueError("Custom themes require an images directory containing 1.png through 40.png")


def linux_assets(raw: bytes) -> None:
    if len(raw) != ART_BYTES:
        raise ValueError("Invalid Linux icon stream length")
    offset = 0
    for i, (width, height) in enumerate(assets.SD_GEOMETRY, 1):
        if not raw.startswith(assets._header(width, height), offset):
            raise ValueError(f"Wrong Linux icon header for slot {i}")
        offset += assets.IMAGE.size + 3 * width * height


def linux_payload(source: Path, profile: str | None = None, images: Path | None = None) -> tuple[str, bytes]:
    data = json.loads(source.read_text(encoding="utf-8"), object_pairs_hook=profiles.unique)
    if not isinstance(data, dict) or not isinstance(data.get("profile"), str):
        raise ValueError("Expected a Linux theme source with a profile")
    target = data["profile"]
    if target not in TARGETS or (profile is not None and profile != target):
        raise ValueError("Linux device profile mismatch")
    identity, version = data.get("theme"), data.get("version")
    if images is None and source.parent.parent.name == "linux":
        if source.parent.name != target:
            raise ValueError("Linux source directory and profile disagree")
        folder = source.parents[2] / "images"
        if folder.exists() or bundle._is_link(folder):
            images = folder
    appearance = data.get("appearance", "custom" if "design" in data else "console")
    art, hero = linux_art(appearance, images)
    linux_assets(art)
    family = TARGETS[target][1]
    layout = profiles.compile_profile(family, True, dict(data, profile=family), external=True, hero=hero)
    release.validate_layout(family, layout)
    header = linux_header(target, identity, version, len(layout))
    return f"{identity}-{version}-{target}.tmtl", header + layout + art


def linux_verify(raw: bytes, profile: str, public_key) -> str:
    overhead = HEADER.size + ART_BYTES + SIGNATURE_BYTES
    if not overhead + profiles.layout.HEADER_SIZE <= len(raw) <= overhead + MAX_LAYOUT:
        raise ValueError("Wrong Linux package length")
    bundle._check_signature(public_key, raw[-SIGNATURE_BYTES:], raw[:-SIGNATURE_BYTES])
    _, _, _, size, name, semver = HEADER.unpack_from(raw)
    identity = name.rstrip(b"\0").decode("ascii")
    version = semver.rstrip(b"\0").decode("ascii")
    if size != len(raw) - overhead or not raw.startswith(linux_header(profile, identity, version, size)):
        raise ValueError("Invalid Linux package header or device mismatch")
    end = HEADER.size + size
    release.validate_layout(TARGETS[profile][1], raw[HEADER.size:end])
    linux_assets(raw[end:-SIGNATURE_BYTES])
    return f"{identity}-{version}-{profile}.tmtl"


def linux_pack(source: Path, destination: Path, key, profile: str | None = None,
               images: Path | None = None) -> Path:
    name, payload = linux_payload(source, profile, images)
    bundle._write_tree(destination, {name: payload + key.sign(payload)})
    return destination / name


def linux_pngs() -> dict[str, bytes]:
    """Export the native RGB565 and alpha planes as editable, round-trippable PNGs."""
    import io
    from PIL import Image

    raw, _ = linux_art("native", None)
    offset = 0
    result = {}
    for i, (w, h) in enumerate(assets.SD_GEOMETRY, 1):
        start = offset + assets.IMAGE.size
        end = start + 2 * w * h
        offset = end + w * h
        image = Image.frombytes("RGB", (w, h), raw[start:end], "raw", "BGR;16")
        image.putalpha(Image.frombytes("L", (w, h), raw[end:offset]))
        stream = io.BytesIO()
        image.save(stream, "PNG")
        result[f"images/{i}.png"] = stream.getvalue()
    return result


def linux_init(out: Path, targets: list[str], identity: str, version: str,
               appearance: str, menu: str | None) -> None:
    if __package__:
        from . import theme_author
    else:
        import theme_author

    linux_identity(identity, version)
    if not targets or len(set(targets)) != len(targets) or not set(targets) <= TARGETS.keys():
        raise ValueError("Expected distinct Linux targets")
    files = {}
    for profile in targets:
        family = TARGETS[profile][1]
        data = theme_author.template(family, appearance, identity, version, menu)
        data["profile"] = profile
        files[f"linux/{profile}/theme.json"] = (json.dumps(data, indent=2) + "\n").encode()
    if appearance == "custom":
        files.update(linux_pngs())
    out.mkdir(parents=True, exist_ok=False)
    bundle._write_tree(out, files)


def linux_sdk() -> dict:
    layout = profiles.layout
    targets = {}
    for name, (number, family) in TARGETS.items():
        registry_id = profiles.PROFILES.index(family) + 1
        cols, rows = layout.GRID_MAX[registry_id - 1]
        targets[name] = {
            "id": number, "layout_family": registry_id, "max_columns": cols, "max_rows": rows,
            "routes": [{k: v for k, v in r.items() if k != "profiles"} for r in layout.registry(registry_id)],
        }
    design = release.design.capabilities()
    del design["supported_profile_ids"]
    return {
        "format": "TMLX", "version": 1, "header_bytes": HEADER.size, "signature": "Ed25519",
        "targets": targets, "fields": sorted(profiles.FIELDS), "optional_fields": ["appearance", "design"],
        "theme": {"pattern": release.IDENTITY.pattern, "max_length": 47, "reserved_prefix": "builtin."},
        "release": {"pattern": release.SEMVER.pattern, "max_length": 15},
        "display": "rgb", "palette": profiles.TOKENS, "appearance": ["console", "native", "custom"],
        "minimum_contrast": {"ratio": 4.5, "ink": ["ink", "muted"], "background": ["canvas", "panel"]},
        "layout": {"contract": layout.CONTRACT.hex(), "max_bytes": MAX_LAYOUT,
                   "dashboard": layout.DASHBOARD, "dashboard_gap": [0, 6], "flow_gap": [0, 8],
                   "rail_rows": 1, "list_columns": 1, "minimum_rows_except_rail": 2,
                   "custom_only": {"menu_modes": layout.INPUT_MODES, "interaction": layout.INTERACTIONS,
                                   "choice_layout": layout.CHOICE_LAYOUTS, "design": design}},
        "images": [{"file": f"{i}.png", "slot": name, "width": w, "height": h}
                   for i, (name, (w, h)) in enumerate(zip(assets.ASSET_NAMES, assets.SD_GEOMETRY, strict=True), 1)],
        "image_policy": "Provide a complete set for custom. Optional complete sets override console or native art.",
        "optional_custom_image": "hero.png (64x64)",
    }


def linux_main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    init = commands.add_parser("init", help="Create a new author project")
    init.add_argument("--profile", action="append", choices=TARGETS, help="Repeat per device, default all")
    init.add_argument("--id", required=True)
    init.add_argument("--version", default="1.0.0")
    init.add_argument("--appearance", default="custom", choices=("native", "custom", "console"))
    init.add_argument("--menu", choices=profiles.layout.DASHBOARD)
    init.add_argument("--out", type=Path, required=True, help="New directory")
    for action in ("check", "pack"):
        build = commands.add_parser(action)
        build.add_argument("--source", type=Path, required=True)
        build.add_argument("--profile", choices=TARGETS)
        build.add_argument("--images", type=Path, help="Defaults to the theme project's images directory")
        if action == "pack":
            build.add_argument("--private-key", type=Path, required=True)
            build.add_argument("--out", type=Path, required=True, help="Output directory")
    verify = commands.add_parser("verify")
    verify.add_argument("--package", type=Path, required=True)
    verify.add_argument("--public-key", type=Path, required=True)
    verify.add_argument("--profile", choices=TARGETS, required=True)
    commands.add_parser("sdk").add_argument("--out", type=Path, help="Output JSON file (default stdout)")
    args = parser.parse_args()
    try:
        if args.command == "init":
            linux_init(args.out, args.profile or list(TARGETS), args.id, args.version, args.appearance, args.menu)
        elif args.command == "sdk":
            result = json.dumps(linux_sdk(), indent=2) + "\n"
            if args.out:
                bundle._write_tree(args.out.parent, {args.out.name: result.encode()})
            else:
                print(result, end="")
        elif args.command == "check":
            name, payload = linux_payload(args.source, args.profile, args.images)
            print(name, len(payload) + SIGNATURE_BYTES, "bytes including signature")
        elif args.command == "pack":
            key = bundle._key(args.private_key, True)
            print(linux_pack(args.source, args.out, key, args.profile, args.images))
        else:
            if args.package.stat().st_size > HEADER.size + MAX_LAYOUT + ART_BYTES + SIGNATURE_BYTES:
                raise ValueError("Oversized Linux theme package")
            key = bundle._key(args.public_key, False)
            name = linux_verify(args.package.read_bytes(), args.profile, key)
            if name != args.package.name:
                raise ValueError(f"Expected package name {name}")
            print(name, "verified")
    except (ValueError, OSError, TypeError, KeyError, ImportError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    linux_main()
