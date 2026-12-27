"""Build a trusted factory and independently installable signed releases."""

from __future__ import annotations

import argparse
from functools import lru_cache
import hashlib
import io
import os
from pathlib import Path
import struct
import tempfile
import zipfile
import zlib

if __package__:
    from .theme_layout import CONTRACT, VERSION
    from .theme_assets import ASSET_NAMES, SD_GEOMETRY, export_assets, verify_assets
    from .theme_profiles import PROFILES, TOKENS, records
else:
    from theme_layout import CONTRACT, VERSION
    from theme_assets import ASSET_NAMES, SD_GEOMETRY, export_assets, verify_assets
    from theme_profiles import PROFILES, TOKENS, records


TERM = "trailmate.term"
DEFAULT = "builtin.default"
PAYLOAD = f"payload/themes/{TERM}/"
MANIFEST = "signature/manifest.sha256"
SIGNATURE = "signature/release.ed25519.sig"
CORE = ("package.ini", "theme.ini", "theme.tmb", "assets.index")
FACTORY = Path("trailmate/factory")
PACKS = Path("trailmate/packs")
TMFH = struct.Struct("<4sHHQHH32s24s32s32s32s32s32s16s")
TMIX = struct.Struct("<4sHHHHHHQI")
ENTRY = struct.Struct("<48s24s32s32s32sHHHHII32sQI24s")
DEV = 0x8000
VERIFIED = 1
OFFERED = VERIFIED | 2
ARCHIVE_LIMIT = 512 * 1024


def sha(data: bytes) -> bytes:
    return hashlib.sha256(data).digest()


def with_crc(data: bytes) -> bytes:
    return data + struct.pack("<I", zlib.crc32(data))


def contract(profile: str) -> bytes:
    """Bind the renderer vocabulary and device capabilities."""
    assets = (f"{name}:{w}x{h}" for name, (w, h) in zip(ASSET_NAMES, SD_GEOMETRY, strict=True))
    fields = ("TM-UI-3.0", profile, "TMTB-2", CONTRACT.hex(), "TMAI-1", "TMRA-1", *TOKENS, *assets)
    return sha("\n".join(fields).encode("ascii"))


@lru_cache(maxsize=2)
def _assets(term: bool) -> tuple[tuple[str, bytes], ...]:
    with tempfile.TemporaryDirectory() as tmp:
        directory = Path(tmp)
        export_assets(directory, term)
        verify_assets(directory, term)
        return tuple((path.relative_to(directory).as_posix(), path.read_bytes())
                     for path in sorted(directory.rglob("*")) if path.is_file())


def files(profile: str, term: bool) -> dict[str, bytes]:
    identity = TERM if term else DEFAULT
    data = dict(_assets(term))
    common = (f"target_profile_id={profile}\ntheme_api=3.0\ncapability_contract=3.0\n"
              f"contract_sha256={contract(profile).hex()}\n")
    data["package.ini"] = (
        f"kind=package\nid={identity}\nsource_theme_id={identity}\nversion={VERSION}\n"
        f"package_type=theme-bundle\n{common}coverage=full\n"
    ).encode("ascii")
    data["theme.ini"] = (
        f"kind=theme\nid={identity}\n{common}engine=lvgl-v9\n"
        "layout_binary=theme.tmb\nasset_index=assets.index\n"
        f"default_variant={'console' if term else 'native'}\n"
    ).encode("ascii")
    data["theme.tmb"] = records(profile)[int(term)]
    if term and any(len(blob) > 16384 for blob in data.values()):
        raise ValueError("Term asset exceeds the smallest supported SD resource budget")
    return data


def manifest(data: dict[str, bytes]) -> bytes:
    return "".join(f"{sha(blob).hex()} {len(blob)} {name}\n"
                   for name, blob in sorted(data.items())).encode("ascii")


def _zip(data: dict[str, bytes]) -> bytes:
    stream = io.BytesIO()
    with zipfile.ZipFile(stream, "w", allowZip64=False) as archive:
        for name, blob in sorted(data.items()):
            info = zipfile.ZipInfo(name, (1980, 1, 1, 0, 0, 0))
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            archive.writestr(info, blob, compress_type=zipfile.ZIP_STORED)
    if stream.tell() > ARCHIVE_LIMIT:
        raise ValueError("Archive exceeds the smallest supported target budget")
    return stream.getvalue()


def _members(term: dict[str, bytes], identity: str = TERM) -> dict[str, bytes]:
    members = {("package.ini" if path == "package.ini" else f"payload/themes/{identity}/" + path): blob
               for path, blob in term.items()}
    members[MANIFEST] = manifest(members)
    return members


def _key(path: Path, private: bool):
    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey
    pem = path.read_bytes()
    key = (serialization.load_pem_private_key(pem, password=None) if private
           else serialization.load_pem_public_key(pem))
    if not isinstance(key, Ed25519PrivateKey if private else Ed25519PublicKey):
        raise ValueError("Expected an Ed25519 PEM key")
    return key


def _public_id(public) -> bytes:
    from cryptography.hazmat.primitives import serialization
    raw = public.public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    return sha(raw)[:16]


def _header(profile: str, factory: dict[str, bytes], public) -> bytes:
    return with_crc(TMFH.pack(
        b"TMFH", 1, 0, 1, 1, 0, contract(profile), VERSION.encode(),
        *(sha(factory[name]) for name in CORE), sha(manifest(factory)),
        _public_id(public) if public else bytes(16),
    ))


def _write_tree(root: Path, data: dict[str, bytes]) -> None:
    for name, blob in data.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        with path.open("xb") as file:
            file.write(blob)
            file.flush()
            os.fsync(file.fileno())
        if path.read_bytes() != blob:
            raise OSError(f"Read-back failed for {name}")


def _snapshot(profile: str, term: dict[str, bytes], archive: bytes, flags: int) -> bytes:
    number = PROFILES.index(profile) + 1
    entry = with_crc(ENTRY.pack(
        TERM.encode(), VERSION.encode(), sha(archive),
        sha(term["theme.tmb"]), sha(term["assets.index"]),
        number, flags, 1, 0, sum(map(len, term.values())), len(archive),
        contract(profile), 0, 1, b"Term",
    ))
    return with_crc(TMIX.pack(
        b"TMIX", 1, 0, len(entry), 16 if number >= 7 else 8, 1, 0, 1, zlib.crc32(entry),
    )) + entry


def _is_link(path: Path) -> bool:
    return path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction())


def _sd_paths(sd: Path, archive: bytes) -> tuple[Path, Path, Path]:
    directory = sd / PACKS
    for part in (sd, sd / "trailmate", directory, directory / "index", directory / ".staging",
                 directory / "themes", directory / "themes" / TERM,
                 directory / "themes" / TERM / "versions"):
        if _is_link(part):
            raise ValueError(f"Invalid SD root component {part}")
    version = directory / "themes" / TERM / "versions" / f"{VERSION}-{sha(archive).hex()[:8]}"
    if _is_link(version):
        raise ValueError("Invalid version directory")
    return directory / "index", directory / ".staging", version


def _metadata(index: Path) -> list[Path]:
    if not index.exists():
        return []
    return [p for p in index.iterdir() if p.name.casefold().startswith("theme-")]


def _install(sd: Path, profile: str, term: dict[str, bytes], archive: bytes, flags: int) -> bytes:
    # Provision a fresh index only. Never replace another installed version,
    # a pending activation, or an on-device database with a single-entry fixture.
    index, stage, version = _sd_paths(sd, archive)
    if _metadata(index):
        raise ValueError("An SD theme database already exists. Refusing to replace it.")
    index.mkdir(parents=True, exist_ok=True)
    stage.mkdir(exist_ok=True)
    version.parent.mkdir(parents=True, exist_ok=True)
    if version.exists() or version.is_symlink():
        raise ValueError("Version directory already exists")
    snapshot = _snapshot(profile, term, archive, flags)
    with tempfile.TemporaryDirectory(dir=stage) as tmp:
        candidate = Path(tmp) / "payload" / "themes" / TERM
        _write_tree(candidate, term)
        _write_tree(Path(tmp), {"snapshot": snapshot})
        candidate.rename(version)
        (Path(tmp) / "snapshot").rename(index / "theme-index.a")
    if (index / "theme-index.a").read_bytes() != snapshot:
        raise OSError("Could not confirm SD index")
    return snapshot


if __package__:
    from . import theme_release as release, theme_card as card
else:
    import theme_release as release
    import theme_card as card


def _assemble(out: Path, profile: str, key) -> None:
    root = out / profile
    root.mkdir(parents=True, exist_ok=False)
    factory = files(profile, False)
    term = files(profile, True)
    package = _members(term)
    header = _header(profile, factory, key.public_key() if key else None)
    metadata = {"factory-theme.header": header}
    if key:
        metadata["factory-theme.signature"] = key.sign(header)
        term, archive = release.package(term, profile, TERM, VERSION, key)
    else:
        archive = _zip(package)
    suffix = ".tmt" if key else ".unsigned.fixture"
    _write_tree(root, {f"{TERM}-{VERSION}-{profile}{suffix}": archive})
    _write_tree(root / "ffat" / FACTORY, metadata)
    _write_tree(root / "ffat" / FACTORY / "themes" / DEFAULT, factory)
    index = (card.operate(root / "sd", profile, term, archive, "install", TERM, VERSION) if key
             else _install(root / "sd", profile, term, archive, DEV))
    pins = {
        "archive": archive, "index": index, "default_tmb": factory["theme.tmb"],
        "term_tmb": term["theme.tmb"], "default_assets": factory["assets.index"],
        "term_assets": term["assets.index"], "factory_header": header,
    }
    text = "".join(f"{name}={sha(data).hex()}\n" for name, data in pins.items())
    _write_tree(root, {"pins.txt": text.encode("ascii")})


def _check_signature(key, signature: bytes, data: bytes) -> None:
    from cryptography.exceptions import InvalidSignature
    try:
        key.verify(signature, data)
    except InvalidSignature as error:
        raise ValueError("Invalid Ed25519 signature") from error


def verify_factory(root: Path, profile: str, public_key: Path) -> None:
    key = _key(public_key, False)
    factory = files(profile, False)
    expected = _header(profile, factory, key)
    metadata = root / FACTORY
    if (metadata / "factory-theme.header").read_bytes() != expected:
        raise ValueError("Unexpected factory header or profile")
    _check_signature(key, (metadata / "factory-theme.signature").read_bytes(), expected)
    directory = metadata / "themes" / DEFAULT
    if {p.relative_to(directory).as_posix() for p in directory.rglob("*") if p.is_file()} != set(factory):
        raise ValueError("Unexpected factory file set")
    for name, data in factory.items():
        path = directory / name
        if path.is_symlink() or path.stat().st_size != len(data) or path.read_bytes() != data:
            raise ValueError(f"Factory payload mismatch in {name}")


def verify_bundle(archive: Path, profile: str, public_key: Path, sd: Path | None = None,
                  *, operation: str = "install") -> None:
    """Validate a signed release against the firmware SDK, independent of local theme sources."""
    key = _key(public_key, False)
    identity, version, data, raw = release.load(archive, profile, key)
    if sd is not None:
        return card.operate(sd, profile, data, raw, operation, identity, version)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    operations = ("offer", "install", "uninstall", "repair", "update", "activate", "activate-grid", "rollback")
    for name in ("fixture", "sign", "pack", "verify", "verify-factory", "list", "restore", *operations):
        command = commands.add_parser(name)
        command.add_argument("--profile", choices=PROFILES, required=name not in ("fixture", "sign"))
        if name in ("fixture", "sign", "pack"):
            command.add_argument("--out", type=Path, required=True)
            if name != "fixture":
                command.add_argument("--private-key", type=Path, required=True)
            if name == "pack":
                command.add_argument("--source", type=Path, required=True)
                command.add_argument("--images", type=Path)
        elif name in ("list", "restore"):
            command.add_argument("--sd", type=Path, required=True)
        else:
            command.add_argument("--public-key", type=Path, required=True)
            command.add_argument("--root" if name == "verify-factory" else "--archive",
                                 type=Path, required=True)
            if name in operations:
                command.add_argument("--sd", type=Path, required=True)
    args = parser.parse_args()
    if args.command in ("list", "restore"):
        db = card.Card(args.sd, args.profile)
        if args.command == "restore":
            db.select(0, forget=True)
        for r in db.rows:
            status = ("pending" if db.phase else "active") if r.reference == db.current else (
                "previous" if r.reference == db.previous else "inactive")
            print(r.identity, r.version, r.archive.hex(), "available" if r.offered else status)
    elif args.command == "pack":
        print(release.pack_source(args.source, args.profile, _key(args.private_key, True),
                                  args.out, args.images))
    elif args.command in ("fixture", "sign"):
        key = _key(args.private_key, True) if args.command == "sign" else None
        for profile in ([args.profile] if args.profile else PROFILES):
            _assemble(args.out, profile, key)
            print(profile, "signed" if key else "UNSIGNED DEVELOPMENT FIXTURE")
    elif args.command == "verify-factory":
        verify_factory(args.root, args.profile, args.public_key)
    else:
        verify_bundle(args.archive, args.profile, args.public_key, getattr(args, "sd", None),
                      operation=args.command)


if __name__ == "__main__":
    main()
