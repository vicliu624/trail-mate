"""Create and validate a data-only theme extension without a release key or GUI."""
import argparse
import json
from pathlib import Path
import tempfile

if __package__:
    from . import theme_assets, theme_bundle as bundle, theme_design, theme_profiles
else:
    import theme_assets
    import theme_bundle as bundle
    import theme_design
    import theme_profiles


def template(profile, appearance, identity, version, menu=None):
    bundle.release.validate_name(identity, version)
    if menu is not None and (appearance != "custom" or menu not in theme_profiles.layout.DASHBOARD):
        raise ValueError("A launcher mode requires custom appearance and a supported menu")
    source = theme_profiles.source(profile, appearance == "console")
    source.update(theme=identity, version=version, appearance=appearance)
    if appearance == "custom":
        if bundle.PROFILES.index(profile) + 1 not in theme_design.PROFILE_IDS:
            raise ValueError(f"{profile} supports native or console only")
        source["palette"] = dict(zip(theme_profiles.TOKENS, (
            "#0A1725", "#132D3B", "#254962", "#7398A4", "#FFFFFF",
            "#B8D3DA", "#92F3C3", "#FFDB72", "#FF9898", "#86DAFF"), strict=True))
        # Starter geometry is editable data. Never infer interaction from an ID.
        mode = menu or "grid"
        columns, rows, gap, icon = {
            "grid": (3, 2, 4, 48), "pages": (3, 2, 4, 52),
            "rail": (3, 1, 6, 64), "list": (1, 4, 0, 28),
        }[mode]
        grid = {"type": mode, "columns": columns, "rows": rows, "gap": gap,
                "fixed": ["shell.status", "shell.notification"],
                "children": [{"slot": "shell.menu.items"}]}
        source["layouts"]["shell.dashboard"] = grid
        alternate = dict(grid, rows=3) if mode == "list" else dict(grid, columns=4)
        source["alternate"] = {"shell.dashboard": alternate}
        source["design"] = {
            "launcher": {"panel": "none", "orientation": "row" if mode == "list" else "column",
                         "meter": mode != "grid",
                         "decoration": "pointer" if mode == "list" else "plain", "icon": icon},
            "alternate_launcher": {"icon": 36 if mode == "list" else 40},
            "surfaces": {"card": {"fill": "panel", "width": 0},
                         "focus": {"fill": "selected", "radius": 10, "width": 0},
                         "pressed": {"fill": "accent", "radius": 8, "width": 0},
                         "map": {"fill": "panel", "stroke": "accent", "radius": 6}},
            "chat": {"shape": "tail", "sender": "accent", "avatar": "initial"},
        }
    theme_profiles.compile_profile(profile, True, source, external=True)
    return source


def initialize(directory, profiles, appearance, identity, version, menu=None):
    if len(set(profiles)) != len(profiles):
        raise ValueError("Duplicate profile")
    sources = [template(p, appearance, identity, version, menu) for p in profiles]
    directory.mkdir(parents=True, exist_ok=False)
    (directory / "images").mkdir()
    for data in sources:
        path = directory / "profiles" / data["profile"] / "theme.json"
        path.parent.mkdir(parents=True)
        path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")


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
    return theme_assets._header(width, height) + rgb + rgba[3::4]


def import_png(directory, output, appearance):
    """Convert only explicitly supplied PNG slots into a fresh, flat directory."""
    sizes = {str(i): size for i, size in enumerate(theme_assets.SD_GEOMETRY, 1)}
    if appearance == "native":
        sizes["18"] = (bundle.release.native.WIDTH, bundle.release.native.HEIGHT)
    if appearance == "custom":
        sizes["hero"] = (64, 64)
    assets = {}
    for path in sorted(directory.iterdir()):
        if (not path.is_file() or bundle._is_link(path) or path.suffix != ".png"
                or path.stem not in sizes):
            raise ValueError(f"Unexpected PNG asset {path.name}")
        assets[path.stem + ".bin"] = png_asset(path, *sizes[path.stem])
    if not assets:
        raise ValueError("No PNGs found")
    output.mkdir(parents=True, exist_ok=False)
    for name, data in assets.items():
        (output / name).write_bytes(data)


def check(directory, images=None, require_all=False):
    """Run the public release paths with ephemeral trust and a disposable card."""
    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

    profiles = directory / "profiles"
    images = images if images is not None else directory / "images"
    if not images.is_dir():
        raise ValueError("Missing images directory. Use an empty directory to inherit all images.")
    inherited = [i for i in range(1, 41) if not (images / f"{i}.bin").is_file()]
    if inherited and require_all:
        raise ValueError(f"Missing image slots {inherited}")
    names = sorted(p.name for p in profiles.iterdir())
    if not names or not set(names) <= set(bundle.PROFILES):
        raise ValueError("Expected profiles/<profile>/theme.json for each target")
    key = Ed25519PrivateKey.generate()
    report = []
    releases = set()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        public = root / "test.pem"
        public.write_bytes(key.public_key().public_bytes(
            serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))
        sd = root / "sd"
        for name in names:
            source = profiles / name / "theme.json"
            data = json.loads(source.read_text(encoding="utf-8"), object_pairs_hook=theme_profiles.unique)
            if type(data) is not dict or "appearance" not in data:
                raise ValueError(f"{name} must explicitly declare appearance in author projects")
            archive = bundle.release.pack_source(source, name, key, root / "packages", images)
            releases.add((data["theme"], data["version"]))
            if len(releases) > 1:
                raise ValueError("Use one identity and version across the project")
            for operation in ("offer", "install", "activate", "activate-grid"):
                bundle.verify_bundle(archive, name, public, sd, operation=operation)
                card = bundle.card.Card(sd, name)
                row, = card.rows
                if (row.offered != (operation == "offer") or
                        card.mode != {"offer": 0, "install": 0, "activate": 1, "activate-grid": 2}[operation]):
                    raise ValueError(f"Unexpected card state after {operation}")
            tmb = (row.root(card) / "theme.tmb").read_bytes()
            card.select(0, forget=True)
            bundle.verify_bundle(archive, name, public, sd, operation="uninstall")
            if bundle.card.Card(sd, name).rows:
                raise ValueError(f"Uninstall did not clear {name}")
            report.append({"profile": name, "appearance": data["appearance"],
                           "theme_api": "3." + str(bundle.release.api_minor({"theme.tmb": tmb})),
                           "routes": len(data["layouts"]), "alternate_overrides": len(data["alternate"]),
                           "archive_bytes": archive.stat().st_size, "layout_bytes": len(tmb),
                           "layout_sha256": bundle.sha(tmb).hex(),
                           "inherited_art": "factory" if data["appearance"] == "native" else "Term",
                           "inherited_slots": inherited, "hero": (images / "hero.bin").is_file()})
    identity, version = releases.pop()
    return {"theme": identity, "version": version, "profiles": report,
            "scope": "Host packaging and disposable SD lifecycle only. No device or visual acceptance."}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    init = commands.add_parser("init", help="Create a new author project")
    init.add_argument("--profile", action="append", choices=bundle.PROFILES, required=True)
    init.add_argument("--id", required=True)
    init.add_argument("--version", default="1.0.0")
    init.add_argument("--menu", choices=tuple(theme_profiles.layout.DASHBOARD),
                      help="Custom launcher. Rail, list, pages and page interactions require API 3.2.")
    png = commands.add_parser("png", help="Convert exact-size numbered PNGs with Pillow")
    png.add_argument("--input", type=Path, required=True)
    for command in (init, png):
        command.add_argument("--appearance", choices=("native", "custom", "console"), required=True)
        command.add_argument("--out", type=Path, required=True)
    verify = commands.add_parser("check", help="Simulate packaging and the host SD lifecycle")
    verify.add_argument("directory", type=Path)
    verify.add_argument("--images", type=Path)
    verify.add_argument("--require-all-images", action="store_true")
    args = parser.parse_args()
    try:
        if args.action == "init":
            initialize(args.out, args.profile, args.appearance, args.id, args.version, args.menu)
        elif args.action == "png":
            import_png(args.input, args.out, args.appearance)
        else:
            print(json.dumps(check(args.directory, args.images, args.require_all_images), indent=2))
    except (OSError, ImportError, ValueError, KeyError, TypeError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
