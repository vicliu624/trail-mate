"""Optional signed TMD1 surfaces and variant controls for standard ESP color screens."""
from __future__ import annotations

import re
import struct
import zlib

if __package__:
    from . import theme_assets as assets, theme_profiles as profiles
else:
    import theme_assets as assets
    import theme_profiles as profiles


VERSION = 3
INPUT_VERSION = 4
PROFILE_IDS = (1, 3, 4, 7, 8, 9)
MAGIC = b"TMD1"
FIXED_BYTES = 110
HERO_HEADER = assets._header(64, 64)
HERO_BYTES = len(HERO_HEADER) + 3 * 64 * 64
EXTRAS = {"extra1": "#000000", "extra2": "#FFFFFF", "extra3": "#333333", "extra4": "#DDDDDD"}
PIGMENTS = (*profiles.TOKENS, *EXTRAS)

# The field order below is also the wire order. Each scalar occupies one byte.
SURFACES = {
    # fill, stroke, radius, width
    "panel": ("panel", "rule", 8, 0),
    "card": ("panel", "rule", 8, 1),
    "focus": ("selected", "accent", 8, 2),
    "pressed": ("accent", "ink", 8, 2),
    "bar": ("panel", "rule", 4, 1),
    "map": ("panel", "rule", 6, 1),
    "incoming": ("panel", "rule", 8, 1),
    "outgoing": ("selected", "accent", 8, 1),
    "unverified": ("panel", "warning", 8, 2),
    "failed": ("panel", "error", 8, 2),
    "header": ("panel", "rule", 4, 1),
}


def _number(low, high, default):
    return {"min": low, "max": high, "default": default}


def _enum(*options):
    return {"enum": options, "default": options[0]}


SURFACE = {
    "fill": {"enum": PIGMENTS}, "ink": {"enum": PIGMENTS}, "stroke": {"enum": PIGMENTS},
    "radius": {"min": 0, "max": 24}, "width": {"min": 0, "max": 4},
    "sides": _number(0, 15, 15),
}
CHAT = {
    "padding_x": _number(0, 12, 6), "padding_y": _number(0, 10, 4), "gap": _number(0, 8, 3),
    "shape": _enum("plain", "stepped", "tail"),
    "meta": _enum("natural", "above", "below"),
    "align": _enum("natural", "left", "right", "center"),
    "sender": _enum("normal", "inverted", "accent"),
    "avatar": _enum("none", "initial"), "width": _number(55, 94, 80),
}
RAIL_BANDS = ("top", "bottom")
LAUNCHER = {
    "panel": _enum("none", "left", "right", *RAIL_BANDS), "percent": _number(24, 48, 36),
    "art": _enum("none", "icon", "logo", "hero"), "orientation": _enum("auto", "row", "column"),
    "padding": _number(0, 8, 3), "decoration": _enum("plain", "brackets", "book", "pointer"),
    "meter": _enum(False, True), "dashboard": _enum("auto", "hide", "show"),
    "icon": {"min": 16, "max": 64, "special": 0, "default": 0},
}


def capabilities():
    return {
        "tmtb_version": VERSION, "magic": MAGIC.decode(), "supported_profile_ids": PROFILE_IDS,
        "fixed_bytes": FIXED_BYTES, "max_layout_bytes": 16384, "optional": True,
        "colors": EXTRAS, "surfaces": list(SURFACES), "surface_fields": SURFACE,
        "surface_defaults": {name: dict(zip(("fill", "stroke", "radius", "width"), row))
                             for name, row in SURFACES.items()},
        "ink_policy": "Prefer ink, otherwise select a contrasting pigment. Explicit pairs require 4.5:1.",
        "minimum_contrast": 4.5, "chat": CHAT, "launcher": LAUNCHER,
        "alternate_launcher": {"inherits": "launcher", "fields": LAUNCHER},
        "hero": {"name": "hero.bin", "format": "RGB565A8", "width": 64, "height": 64,
                 "header_hex": HERO_HEADER.hex(), "image_bytes": HERO_BYTES, "fallback": "logo"},
        "wire_order": {"colors": list(EXTRAS), "surface_fields": list(SURFACE),
                       "chat": list(CHAT), "launcher": list(LAUNCHER)},
    }


def _fields(path, data, allowed):
    if type(data) is not dict:
        raise ValueError(f"{path} must be an object")
    for key in data:
        if key not in allowed:
            raise ValueError(f"Unknown field {path}.{key}")
    return data


def _encode(path, data, fields):
    _fields(path, data, fields)
    buf = bytearray()
    for key, spec in fields.items():
        value = data[key] if key in data else spec["default"]
        if "enum" in spec:
            choices = spec["enum"]
            if type(value) is not type(choices[0]) or value not in choices:
                raise ValueError(f"Invalid {path}.{key}, expected one of {choices}")
            value = choices.index(value)
        elif type(value) is not int or not (spec["min"] <= value <= spec["max"] or value == spec.get("special")):
            raise ValueError(f"Invalid {path}.{key}")
        buf.append(value)
    return buf


def _validate_fields(raw, fields, path):
    for (name, spec), n in zip(fields.items(), raw, strict=True):
        if "enum" in spec:
            if n >= len(spec["enum"]):
                raise ValueError(f"Invalid {path}.{name} index")
        elif not (spec["min"] <= n <= spec["max"] or n == spec.get("special")):
            raise ValueError(f"Invalid {path}.{name}")


def _contrast(a, b):
    return (max(a, b) + 0.05) / (min(a, b) + 0.05)


def _levels(rgb):
    return [profiles.luminance(rgb[k:k+3]) for k in range(0, len(rgb), 3)]


def required_version(modes, record):
    sdk = profiles.layout
    if any(sdk.DASHBOARD[k] in modes for k in sdk.INPUT_MODES):
        return INPUT_VERSION
    # The first entry is always the dashboard. Nonzero flow height is an interaction.
    end = sdk.HEADER_SIZE + record[38] * sdk.DIRECTORY.size
    entries = sdk.DIRECTORY.iter_unpack(record[sdk.HEADER_SIZE + sdk.DIRECTORY.size:end])
    return INPUT_VERSION if any(a[1] or b[1] for _, _, _, a, b in entries) else VERSION


def validate(number, palette, suffix, modes=(0, 0)):
    """Recheck installed data independently of the authoring JSON."""
    if (number not in PROFILE_IDS or len(suffix) < FIXED_BYTES or suffix[:4] != MAGIC
            or suffix[4] > 1 or len(suffix) != FIXED_BYTES + suffix[4] * HERO_BYTES):
        raise ValueError("Invalid design extension or target")
    if suffix[4] and not suffix[FIXED_BYTES:].startswith(HERO_HEADER):
        raise ValueError("Expected a 64x64 RGB565A8 hero")
    levels = _levels(palette + suffix[5:17])
    offset = 17
    for name in SURFACES:
        row = suffix[offset:offset+len(SURFACE)]
        _validate_fields(row, SURFACE, name)
        if _contrast(levels[row[0]], levels[row[1]]) < 4.5:
            raise ValueError(f"Illegible {name} fill/ink pair")
        offset += len(SURFACE)
    _validate_fields(suffix[offset:offset+len(CHAT)], CHAT, "chat")
    offset += len(CHAT)
    dashboard = profiles.layout.DASHBOARD
    book = LAUNCHER["decoration"]["enum"].index("book")
    for name, mode in zip(("launcher", "alternate_launcher"), modes, strict=True):
        row = suffix[offset:offset+len(LAUNCHER)]
        _validate_fields(row, LAUNCHER, name)
        settings = dict(zip(LAUNCHER, row, strict=True))
        panel = LAUNCHER["panel"]["enum"][settings["panel"]]
        if panel in RAIL_BANDS:
            if mode != dashboard["rail"]:
                raise ValueError(f"{name}.panel {panel} requires rail")
            if settings["art"] or settings["meter"]:
                raise ValueError(f"{name}.panel {panel} requires art=none and meter=false")
        elif mode not in (0, dashboard["grid"]) and panel != "none":
            raise ValueError(f"{name}.panel {panel} is unavailable for rail, list and pages")
        if mode in (dashboard["rail"], dashboard["list"]) and settings["decoration"] == book:
            raise ValueError(f"{name}.decoration book requires grid or pages")
        offset += len(LAUNCHER)
    assert offset == FIXED_BYTES


def encode(record, design, hero=None):
    """Append the signed extension after the complete, unchanged route directory."""
    _fields("design", design, ("colors", "surfaces", "chat", "launcher", "alternate_launcher"))
    extras = _fields("colors", design.get("colors", {}), EXTRAS)
    suffix = bytearray(MAGIC)
    suffix.append(int(hero is not None))
    for key, default in EXTRAS.items():
        color = extras.get(key, default)
        if type(color) is not str or not re.fullmatch("#[a-fA-F0-9]{6}", color):
            raise ValueError(f"Invalid colors.{key}")
        suffix.extend(bytes.fromhex(color[1:]))
    palette = record[8:38]
    levels = _levels(palette + suffix[5:])
    surfaces = _fields("surfaces", design.get("surfaces", {}), SURFACES)
    for name, (fill, stroke, radius, width) in SURFACES.items():
        values = _fields(name, surfaces.get(name, {}), SURFACE)
        row = dict(fill=fill, stroke=stroke, radius=radius, width=width)
        row.update(values)
        if row["fill"] not in PIGMENTS:
            raise ValueError(f"Invalid {name}.fill")
        if "ink" not in row:
            bg = levels[PIGMENTS.index(row["fill"])]
            best = max(range(len(levels)), key=lambda i: _contrast(bg, levels[i]))
            row["ink"] = "ink" if _contrast(bg, levels[PIGMENTS.index("ink")]) >= 4.5 else PIGMENTS[best]
        suffix.extend(_encode(name, row, SURFACE))
    suffix.extend(_encode("chat", design.get("chat", {}), CHAT))
    launcher = design.get("launcher", {})
    suffix.extend(_encode("launcher", launcher, LAUNCHER))
    alternate = _fields("alternate_launcher", design.get("alternate_launcher", {}), LAUNCHER)
    suffix.extend(_encode("alternate_launcher", launcher | alternate, LAUNCHER))
    if hero is not None:
        suffix.extend(hero)
    modes = profiles.layout.dashboard_modes(record)
    validate(record[5], palette, bytes(suffix), modes)
    return upgrade(record, suffix, version=required_version(modes, record))


def upgrade(record, suffix=b"", *, version=VERSION):
    """Native SD presentations use v3 without a design suffix."""
    if len(record) + len(suffix) > 16384:
        raise ValueError("Design exceeds the signed file budget")
    result = bytearray(record)
    result[4] = version
    result[6] = int(bool(suffix))
    struct.pack_into("<H", result, 42, len(record) + len(suffix))
    struct.pack_into("<I", result, 76, zlib.crc32(result[:76]))
    return bytes(result + suffix)
