"""Export or verify the Trail Mate 3.0 layout and 3.0 through 3.2 appearance contracts."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import tempfile

if __package__:
    from . import theme_assets as assets, theme_bundle as bundle, theme_card as card
    from . import theme_design as design
    from . import theme_firmware as firmware, theme_layout as layout, theme_profiles as profiles
    from . import theme_release as release
else:
    import theme_assets as assets
    import theme_bundle as bundle
    import theme_card as card
    import theme_design as design
    import theme_firmware as firmware
    import theme_layout as layout
    import theme_profiles as profiles
    import theme_release as release


ROOT = layout.ROOT
CONTRACT = "3.0"
FORMATS = {"TMTB": 2, "TMIX": 2, "TMTS": 2, "TMRA": 1, "TMAI": 1, "TMAP": 1}
FIXTURES = "route-test-fixtures.bin"
CHECKSUMS = "contract.sha256"
MONO = "modules/ui_mono/include/ui/mono/screens/screen_240x320/"
SCREENS = "modules/ui_shared/include/ui/screens/"
# App IDs and route symbols are different namespaces. A descriptor may be
# compiled out or gated by a feature flag even when its layout is mandatory.
CATALOG = {
    "calculator": ["Calculator"], "cellular": ["CellularStatus", "CellularRadioSettings"],
    "chat": ["ChatInbox", "WatchInbox", "MonoChat"], "contacts": ["Contacts", "MonoContacts"],
    "email": ["CellularEmail"], "energy_sweep": ["Probe", "MonoProtocolProbe"],
    "extensions": ["ExtensionsList", "MonoExtensions"], "geocaching": ["Geocaching"],
    "map": ["Map", "MonoMap"], "music": ["Music"], "network": ["Network", "MonoNetwork"],
    "phone": ["CellularPhone"], "settings": ["SettingsList", "MonoSettings"],
    "shutdown": ["Shutdown"], "sky_plot": ["SkyPlot", "MonoSkyPlot"], "sms": ["CellularSms"],
    "sstv": ["Sstv", "MonoSstv"], "team": ["Team", "MonoTeam"], "tracker": ["Tracker", "MonoTracker"],
    "usb_mass_storage": ["Usb", "MonoUsbStorage"], "walkie_talkie": ["Walkie", "MonoWalkie"],
}


def enum_values(source, name):
    """Read simple C++ declarations, rejecting expressions or ambiguous definitions."""
    text = (ROOT / source).read_text(encoding="utf-8")
    bodies = re.findall(r"enum\s+class\s+" + name + r"\b[^{;]*\{([^{}]+)\}", text)
    if len(bodies) != 1:
        raise ValueError(f"Expected one {name} in {source}")
    values = {}
    value = 0
    for item in bodies[0].strip().rstrip(",").split(","):
        match = re.fullmatch(r"(\w+)(?:\s*=\s*(\d+))?", item.strip())
        if not match or match[1] in values:
            raise ValueError(f"Unrecognized {name} declaration in {source}")
        if match[2]:
            value = int(match[2])
        values[match[1]] = value
        value += 1
    return {"source": source, "enum": name, "values": values}


def firmware_symbols():
    catalog = (ROOT / "modules/ui_shared/src/ui/app_catalog_builder.cpp").read_text(encoding="utf-8")
    declared = set(re.findall(r's_\w+_app\(\s*"([^"]+)"', catalog))
    if declared != CATALOG.keys():
        raise ValueError(f"Update catalog bindings for {sorted(declared ^ CATALOG.keys())}")
    mono = enum_values(MONO + "screen_app.h", "PageKind")
    dispatch = (ROOT / MONO / "page_layout.h").read_text(encoding="utf-8")
    mono["routes"] = dict(re.findall(r"case PageKind::(\w+):\s+return Route::(\w+);", dispatch))
    symbols = {route["symbol"] for route in layout.ROUTES}
    if (mono["routes"].keys() != mono["values"].keys() or
            not set(mono["routes"].values()) <= symbols or
            any(not set(names) <= symbols for names in CATALOG.values())):
        raise ValueError("Firmware page bindings differ from the route registry")
    return {"page_kind": mono, "app_catalog_descriptors": CATALOG}


def action_catalog():
    # Explicit pairs are the only actions that have a layout operand. Other
    # buttons live in atomic groups. A slot suffix is not a callable action ID.
    pairs = [{"route_id": route["id"], "actions": route["actions"]}
             for route in layout.ROUTES if "actions" in route]
    return {
        "reorderable_pairs": pairs,
        "theme_can_dispatch": False,
        "scope": "Only explicit pairs can change internal order. Other controls stay in their slot groups.",
        "enum_scope": "Source-specific firmware values. These are not global action numbers.",
        "firmware_enums": [
            enum_values("modules/ui_presentation/include/ui_presentation/common/ui_action.h", "UiActionKind"),
            enum_values(SCREENS + "chat/chat_compose_components.h", "ActionIntent"),
            enum_values(SCREENS + "chat_watch/chat_compose_components_watch.h", "ActionIntent"),
        ],
    }


def assets_catalog():
    # Resolve both shipped geometries from the same verified TMAI index used
    # to generate firmware pins. The smaller SD logo is intentional.
    rows = [{"id": i, "name": name} for i, name in enumerate(assets.ASSET_NAMES, 1)]
    for term, kind in ((False, "factory"), (True, "sd")):
        data = dict(bundle._assets(term))
        index = data["assets.index"]
        if term and release.asset_index(data) != index:
            raise ValueError("Inconsistent SD asset geometry")
        records = assets.RECORD.iter_unpack(index[assets.INDEX.size:])
        for item, (key, w, h, stride, size, _, _) in zip(rows, records, strict=True):
            if key != item["id"] or size != assets.IMAGE.size + 3*w*h:
                raise ValueError("Inconsistent asset record")
            item[kind] = {"width": w, "height": h, "stride": stride, "image_bytes": size,
                          "header_hex": assets._header(w, h).hex()}
    return {"record_bytes": assets.RECORD.size, "image_format": "RGB565A8", "assets": rows}


def targets():
    if len(profiles.PROFILES) != 9 or set(firmware.TARGETS.values()) != set(profiles.PROFILES):
        raise ValueError("Missing firmware target mapping")
    fixtures = bytearray()
    items = []
    with tempfile.TemporaryDirectory() as empty:
        for number, name in enumerate(profiles.PROFILES, 1):
            capacity = card.Card(Path(empty), name).capacity
            index = card.snapshot(capacity, [], 1)
            if (bundle.TMIX.unpack_from(index)[:5] != (b"TMIX", 2, 0, 256, capacity)
                    or capacity != (16 if number >= 7 else 8)):
                raise ValueError(f"Invalid index geometry for {name}")
            routes = layout.registry(number)
            records = {}
            factory, term = profiles.records(name)
            release.validate_layout(name, term)
            metadata = release.metadata(name, bundle.TERM, layout.VERSION)
            contract = bundle.contract(name).hex()
            fields = (f"theme_api={CONTRACT}", f"capability_contract={CONTRACT}",
                      f"contract_sha256={contract}")
            if any(field not in metadata["theme.ini"].decode("ascii").splitlines() for field in fields):
                raise ValueError(f"Incompatible release contract for {name}")
            for identity, blob in ((bundle.DEFAULT, factory), (bundle.TERM, term)):
                records[identity] = {"offset": len(fixtures), "length": len(blob),
                                     "sha256": bundle.sha(blob).hex()}
                fixtures.extend(blob)
            columns, rows = layout.GRID_MAX[number - 1]
            items.append({
                "id": number, "profile": name,
                "sd_hardware": name != "twatch_compact",
                "index_directory": f"trailmate/packs/index/{name}/",
                "targets": sorted(target for target, profile in firmware.TARGETS.items() if name == profile),
                "contract_sha256": contract,
                "display": "paper" if term[7] else "rgb",
                "grid": {"max_columns": columns, "max_rows": rows,
                         "multi_column_max_rows": 4 if term[7] else rows},
                "required_routes": [r["id"] for r in routes],
                "interaction_routes": {
                    r["route"]: choices for r in routes
                    if (choices := layout.interaction_options(number, r, custom=True))
                },
                "installed_theme_record_capacity": capacity, "index_bytes": len(index),
                "fixtures": records,
            })
    return items, bytes(fixtures)


def dashboard_capabilities():
    """Opt-in controls on the existing dashboard route."""
    return {
        "route": "shell.dashboard", "flags": layout.DASHBOARD,
        "required_fields": ["type", "columns", "rows", "gap", "fixed", "children"],
        "gap": [0, 6],
        "firmware_input_modes": list(layout.INPUT_MODES),
        "mode_source": "Firmware controls input, focus and activation. No custom handlers.",
        "extension": {
            "theme_api": "3.2", "tmtb_version": design.INPUT_VERSION, "receipt_version": 3,
            "index_minor": 2, "appearance": "custom", "supported_profile_ids": design.PROFILE_IDS,
            "selection": "Required when either resolved variant uses a dashboard input mode or a page interaction.",
            "launcher_constraints": "Applied separately to the resolved launcher of each variant.",
            "panel": {"rail": ["none", *design.RAIL_BANDS], "list": ["none"], "pages": ["none"]},
            "rail_band": {
                "panels": design.RAIL_BANDS, "art": "none", "meter": False,
                "focused_title_relative_to_icons": {"top": "above", "bottom": "below"},
                "percent": design.LAUNCHER["percent"], "percent_target": "upper_clock_area_height",
                "clock_area": ["date", "time"], "status_position": "top",
            },
            "forbid_book": ["rail", "list"],
            "limits_by_profile": {
                profiles.PROFILES[i - 1]: {
                    "rail": {"columns": [1, layout.rail_columns(i)], "rows": [1, 1]},
                    "list": {"columns": [1, 1], "rows": [2, rows]},
                    "pages": {"columns": [1, cols], "rows": [2, rows]},
                }
                for i, (cols, rows) in enumerate(layout.GRID_MAX, 1) if i in design.PROFILE_IDS
            },
        },
    }


def sdk_files():
    header = ROOT / "modules/ui_shared/include/ui/theme/layout_routes.inc"
    registry = ROOT / "themes/layouts/routes.json"
    if (json.loads(registry.read_text(encoding="utf-8"), object_pairs_hook=profiles.unique) != layout.ROUTES
            or header.read_text(encoding="ascii") != layout.include()):
        raise ValueError("Route registry and firmware include differ")
    if (layout.VERSION.rsplit(".", 1)[0] != CONTRACT or layout.HEADER_SIZE != 80
            or layout.DIRECTORY.size != 12 or bundle.ENTRY.size + 4 != 256
            or card.STATE.size + 4 != 84 or release.AUTH.size + 64 != 320):
        raise ValueError("SDK version or wire geometry changed")
    matrix, fixtures = targets()
    capabilities = {
        "capability_contract": CONTRACT, "theme_api": CONTRACT, "formats": FORMATS,
        "supported_theme_apis": ["3.0", "3.1", "3.2"],
        "appearance": {"console": {"tmtb_version": 2, "images": "sd",
                                   "theme_api": "3.0", "receipt_version": 1},
                       "native": {"tmtb_version": 3, "images": "factory",
                                  "theme_api": "3.1", "receipt_version": 2,
                                  "supported_profile_ids": [item["id"] for item in matrix],
                                  "logo": {"source": "18.bin", "width": release.native.WIDTH,
                                           "height": release.native.HEIGHT,
                                           "source_bytes": release.native.FULL_BYTES,
                                           "tile_width": release.native.WIDTH,
                                           "tile_height": release.native.TILE_HEIGHT,
                                           "tile_header_hex": assets._header(release.native.WIDTH,
                                                                            release.native.TILE_HEIGHT).hex(),
                                           "hash_input": "concatenated tiles including each header",
                                           "tiles": ["assets/18.bin", *sorted(release.native.EXTRA)]},
                                  "required_archive_files": len(bundle.CORE) + len(assets.ASSET_NAMES)
                                                            + 3 + len(release.native.EXTRA)},
                       "custom": {"tmtb_version": 3, "images": "sd", "required": ["design"],
                                  "theme_api": "3.1", "receipt_version": 2,
                                  "supported_theme_apis": ["3.1", "3.2"],
                                  "supported_profile_ids": design.PROFILE_IDS}},
        "design": design.capabilities(),
        "layout_sha256": layout.CONTRACT.hex(), "profile_masks": layout.MASKS, "coverage": "full",
        "coverage_scope": "Every required route needs a layout. Native and feature-gated routes remain registered.",
        "fixture_format": "Concatenated TMTB records in profile order. Use targets.json offsets and lengths.",
        "catalog_scope": "Build descriptors before feature gating. Actual availability is decided by the device.",
        "layout": {"header_bytes": layout.HEADER_SIZE, "entry_bytes": layout.DIRECTORY.size,
                   "dashboard": dashboard_capabilities(),
                   "choice_layout": {
                       "routes": layout.CHOICE_LAYOUTS,
                       "field": "choice_layout", "required": False, "requires": "interaction",
                       "encoding": "Flow width byte. 1 follows the input mode, 2..4 select a presentation.",
                   },
                   "interaction": {
                       "theme_api": "3.2", "tmtb_version": design.INPUT_VERSION,
                       "receipt_version": 3, "index_minor": 2, "appearance": "custom",
                       "supported_profile_ids": design.PROFILE_IDS,
                       "routes": layout.INTERACTIONS, "kinds": ["Row", "Column", "Editor", "Actions"],
                       "variants": ["layouts", "alternate"],
                       "field": "interaction", "required": False,
                       "source": "Firmware-defined modes only. No custom handlers.",
                       "encoding": "Flow height byte. One-based route enum, zero when omitted.",
                       "selection": "Any interaction in either resolved variant requires 3.2.",
                   },
                   "max_slots_per_route": 8, "grid_gap": [0, 6], "grid_min_rows": 2,
                   "flow_gap": [0, 8], "kinds": sorted({r["kind"] for r in layout.ROUTES})},
        "offline_release": {
            "index_record_bytes": bundle.ENTRY.size + 4, "state_bytes": card.STATE.size + 4,
            "index_flags": {"available": bundle.OFFERED, "installed": bundle.VERIFIED},
            "offer": {"command": "offer", "activation_requires_install": True,
                      "uninstall_retains_payload_on_device": True, "device_reads_archive": False},
            "receipt_bytes": release.AUTH.size + 64, "archive_bytes": bundle.ARCHIVE_LIMIT,
            "extracted_bytes": 768 * 1024, "file_count_limit": 96,
            "required_archive_files": len(bundle.CORE) + len(assets.ASSET_NAMES) + 3,
            "sd_image_bytes": 16384, "factory_pack_bytes": assets.PACK_LIMIT,
        },
        "device_validation": "pending", "remote_distribution": "unverified",
        "firmware_owned": ["actions", "state", "risk", "focus", "input", "recovery", "widgets"],
        **firmware_symbols(),
    }
    slots = [{"route_id": route["id"], "required": layout.slots(route),
              "tag": int.from_bytes(layout.wire_hash(route)[:2], "big")} for route in layout.ROUTES]
    tokens = {"order": profiles.TOKENS, "rgb": "#RRGGBB", "paper": ["#000000", "#FFFFFF"],
              "contrast": {"foreground": ["ink", "muted"], "background": ["canvas", "panel"],
                           "minimum_ratio": 4.5}}
    tables = {"capabilities": capabilities, "routes": layout.ROUTES, "actions": action_catalog(),
              "slots": slots, "assets": assets_catalog(), "tokens": tokens, "targets": matrix}
    files = {key + ".json": (json.dumps(value, indent=2, sort_keys=True) + "\n").encode("ascii")
             for key, value in tables.items()}
    files[FIXTURES] = fixtures
    files[CHECKSUMS] = "".join(f"{bundle.sha(blob).hex()}  {name}\n"
                               for name, blob in sorted(files.items())).encode("ascii")
    return files


def check_files(directory, expected):
    if (bundle._is_link(directory) or not directory.is_dir() or
            {p.name for p in directory.iterdir()} != expected.keys()):
        raise ValueError("SDK directory has unexpected or missing files")
    for name, blob in expected.items():
        path = directory / name
        if (bundle._is_link(path) or not path.is_file() or path.stat().st_size != len(blob)
                or path.read_bytes() != blob):
            raise ValueError(f"SDK drift in {name}")


def verify_sdk(directory):
    # Regenerate from trusted sources instead of trusting a rewritable checksum file.
    check_files(directory, sdk_files())


def export_sdk(directory):
    files = sdk_files()
    if bundle._is_link(directory):
        raise ValueError("SDK output must be a regular directory")
    directory.mkdir(parents=True, exist_ok=True)
    for path in directory.iterdir():
        if path.name not in files or bundle._is_link(path) or not path.is_file():
            raise ValueError(f"Unexpected SDK output path: {path}")
    with tempfile.TemporaryDirectory(dir=directory) as tmp:
        for name, blob in files.items():
            path = Path(tmp) / name
            path.write_bytes(blob)
            path.replace(directory / name)
    check_files(directory, files)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--out", type=Path, help="dedicated directory, e.g. build/theme-sdk/3.0")
    mode.add_argument("--verify", type=Path, help="compare every SDK file with this checkout")
    args = parser.parse_args()
    try:
        if args.out:
            export_sdk(args.out)
        else:
            verify_sdk(args.verify)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"Theme SDK (layout {CONTRACT}, appearance APIs 3.0/3.1/3.2), "
          f"{len(profiles.PROFILES)} profiles, {len(layout.ROUTES)} routes, "
          f"layout {layout.CONTRACT.hex()}")


if __name__ == "__main__":
    main()
