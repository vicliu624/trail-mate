"""Compile the bounded ESP presentation contract. No JSON is used on device."""
import argparse
import hashlib
import json
from pathlib import Path
import re
if __package__:
    from . import theme_layout as layout
else:
    import theme_layout as layout

ROOT = Path(__file__).resolve().parents[1]
# Wire order is append-only. Never use sorted filesystem order as a profile ID.
PROFILES = (
    "tdeck_full",
    "twatch_compact",
    "pager_compact_sx1262",
    "pager_compact_lr1121",
    "tdeck_pro_240x320_pcm512a",
    "tdeck_pro_240x320_a7682e",
    "tab5_touch",
    "p4_tft_touch",
    "p4_amoled_touch",
)
TOKENS = "canvas panel selected rule ink muted accent warning error link".split()
SOURCES = ("factory/builtin.default", "official/trailmate.term")
FIELDS = {"profile", "theme", "version", "display", "layouts", "alternate", "palette"}


def unique(items):
    data = dict(items)
    if len(data) != len(items):
        raise ValueError("duplicate field")
    return data


def source(profile, term):
    path = ROOT / "themes" / SOURCES[term] / "profiles" / profile / "theme.json"
    return json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=unique)


def luminance(rgb):
    def channel(n):
        v = n / 255
        return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4
    return sum(channel(c) * w for c, w in zip(rgb, (0.2126, 0.7152, 0.0722)))


def compile_profile(profile, term, data, *, external=False, hero=None):
    paper = profile.startswith("tdeck_pro_")
    removable = external and term
    if (type(data) is not dict or set(data) - {"appearance", "design"} != FIELDS or
            data["profile"] != profile or
            (not removable and (data["theme"] != SOURCES[term].split("/")[1]
                                or data["version"] != layout.VERSION or "design" in data
                                or data.get("appearance") != ("console" if term else "native")
                                or hero is not None)) or
            data["display"] != ("paper" if paper else "rgb") or
            (not term and data["alternate"] != {})):
        raise ValueError(f"invalid identity or layout for {profile}")
    colors = validate_colors(data["palette"], paper)
    appearance = data.get("appearance", "custom" if "design" in data else "console")
    record = layout.binary(PROFILES.index(profile) + 1, term, paper, colors,
                           data["layouts"], data["alternate"], custom=removable and appearance == "custom")
    if not removable:
        return record
    if appearance == "console" and "design" not in data and hero is None:
        return record
    if __package__:
        from . import theme_design
    else:
        import theme_design
    if appearance == "native" and "design" not in data and hero is None:
        return theme_design.upgrade(record)
    if appearance == "custom" and "design" in data:
        return theme_design.encode(record, data["design"], hero)
    raise ValueError("Native and console exclude design and hero. Custom requires design.")


def validate_colors(palette, paper):
    if set(palette) != set(TOKENS):
        raise ValueError("missing or unknown token")
    colors = {}
    for key in TOKENS:
        if not re.fullmatch(r"#[A-Fa-f0-9]{6}", palette[key]):
            raise ValueError(key)
        rgb = bytes.fromhex(palette[key][1:])
        if paper and rgb not in (bytes(3), b"\xff" * 3):
            raise ValueError("non-binary ink")
        colors[key] = rgb
    for fg in ("ink", "muted"):
        for bg in ("canvas", "panel"):
            lo, hi = sorted(luminance(colors[k]) for k in (fg, bg))
            if (hi + 0.05) / (lo + 0.05) < 4.5:
                raise ValueError(f"illegible {fg}/{bg}")
    return b"".join(colors.values())


def records(profile):
    return [compile_profile(profile, term, source(profile, term)) for term in (False, True)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--profile", choices=PROFILES)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    for profile in ([args.profile] if args.profile else PROFILES):
        for i, blob in enumerate(records(profile)):
            if args.out:
                path = args.out / profile / SOURCES[i].split("/")[1]
                path.mkdir(parents=True, exist_ok=True)
                (path / "theme.tmb").write_bytes(blob)
            print(profile, SOURCES[i], hashlib.sha256(blob).hexdigest())


if __name__ == "__main__":
    main()
