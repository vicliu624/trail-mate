"""Bind the factory files, ABI and SD release key. Only development fixtures pin SD files."""
from __future__ import annotations

import argparse
from pathlib import Path
import tempfile

if __package__:
    from . import theme_bundle as bundle
else:
    import theme_bundle as bundle

TARGETS = dict(zip(("tdeck", "lilygo_twatch_s3", "tlora_pager_sx1262", "tlora_pager_lr1121",
                    "tdeck_pro_pcm512a", "tdeck_pro_a7682e", "tab5", "t_display_p4_tft",
                    "t_display_p4_amoled"), bundle.PROFILES))
TARGETS["t_display_p4_tft_lr2021"] = "p4_tft_touch"
TARGETS["t_display_p4_amoled_lr2021"] = "p4_amoled_touch"


def digest(data):
    return "{{" + ",".join(f"0x{v:02x}" for v in bundle.sha(data)) + "}}"


def file_pin(root, path):
    data = path.read_bytes()
    logical = path.relative_to(root).as_posix()
    return f'{{"/{logical}",{len(data)},{digest(data)}}}'


def pin_set(root, directory):
    names = ("package.ini", "theme.ini", "assets.index", "theme.tmb")
    return "{" + ",\n".join(file_pin(root, directory / name) for name in names) + "}"


def build(pair, target, public_key):
    profile = TARGETS[target]
    directory = pair / profile
    flash = directory / "ffat"
    sd = directory / "sd"
    factory = flash / bundle.FACTORY
    default = factory / "themes" / bundle.DEFAULT
    development = not public_key
    index = None
    term = None
    if not development:
        from cryptography.hazmat.primitives import serialization
        bundle.verify_factory(flash, profile, public_key)
        key = bundle._key(public_key, False).public_bytes(
            serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    else:
        # Explicit test mode permits only the byte-identical unsigned fixture.
        key = bytes(32)
        index = (sd / bundle.PACKS / "index/theme-index.a").read_bytes()
        with tempfile.TemporaryDirectory() as tmp:
            reference = Path(tmp)
            bundle._assemble(reference, profile, None)
            ref = reference / profile
            raw = next(ref.glob("*.unsigned.fixture")).read_bytes()
            if (factory / "factory-theme.header").read_bytes() != (
                    ref / "ffat" / bundle.FACTORY / "factory-theme.header").read_bytes():
                raise ValueError("Incorrect factory pair")
        if index != bundle._snapshot(profile, bundle.files(profile, True), raw, bundle.DEV):
            raise ValueError("Fixture index does not match SDK")
        version = f"{bundle.VERSION}-{bundle.sha(raw).hex()[:8]}"
        term = sd / bundle.PACKS / "themes" / bundle.TERM / "versions" / version
        for is_term, folder in enumerate((default, term)):
            for name, data in bundle.files(profile, bool(is_term)).items():
                if (folder / name).read_bytes() != data:
                    raise ValueError(f"Unpaired fixture: {name}")
    if __package__:
        from .theme_assets import INDEX, RECORD
    else:
        from theme_assets import INDEX, RECORD
    factory_rows = (default / "assets.index").read_bytes()[INDEX.size:]
    # Signed firmware knows only the local catalog namespace, never package paths.
    base = "/trailmate/packs/index/" + ("" if development else profile + "/")
    external = digest(index) + ",\n" + pin_set(sd, term) if development else "{}, {}"
    def binary(data):
        return "{{" + ",".join(f"0x{v:02x}" for v in data) + "}}"
    lines = [
        "#pragma once", "#define TM_SIGNED_LIBRARY " + str(int(not development)),
        "namespace ui::skin {",
        f'inline constexpr const char* kProfile = "{profile}";',
        f'inline constexpr const char* kCatalogFiles[] = {{"{base}theme-index.a","{base}theme-index.b"}};',
        f'inline constexpr const char* kSelectionFiles[] = {{"{base}theme-state.a","{base}theme-state.b"}};',
        f'inline constexpr Digest kReleaseKey{binary(key)};',
        f'inline constexpr Digest kSdkContract{binary(bundle.contract(profile))};',
        "inline constexpr FilePin kPackedFactory" + file_pin(flash, default / "assets.bin") + ";",
        "inline constexpr Pins kPins{",
        str(bundle.PROFILES.index(profile) + 1) + ",",
        file_pin(flash, factory / "factory-theme.header") + ",",
        pin_set(flash, default) + ",", external + "};",
        "struct AssetPin { unsigned short w,h; Digest hash; };",
        "inline constexpr AssetPin kAssets[2][40] = {",
    ]
    for is_term in (False, True):
        lines.append("{")
        for i, w, h, _, _, _, sha in RECORD.iter_unpack(factory_rows):
            if is_term:
                w, h = bundle.SD_GEOMETRY[i - 1]
                sha = bundle.sha((term / f"assets/{i}.bin").read_bytes()) if development else bytes(32)
            lines.append(f"{{{w},{h},{binary(sha)}}},")
        lines.append("},")
    lines += ["};", "}"]
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", choices=TARGETS, required=True)
    parser.add_argument("--pair", type=Path, required=True)
    parser.add_argument("--header", type=Path, required=True)
    trust = parser.add_mutually_exclusive_group(required=True)
    trust.add_argument("--public-key", type=Path)
    trust.add_argument("--dev-fixture", action="store_true")
    args = parser.parse_args()
    header = build(args.pair, args.target, args.public_key)
    args.header.parent.mkdir(parents=True, exist_ok=True)
    if not args.header.exists() or header != args.header.read_text(encoding="ascii"):
        args.header.write_text(header, encoding="ascii")
