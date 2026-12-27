"""Cross-check ESP catalogue identities without adding a firmware registry."""

import configparser
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
SHARED = ROOT / "modules/ui_shared"
MONO = ROOT / "modules/ui_mono"
PRESENTATION = ROOT / "modules/ui_presentation"
ESP = ROOT / "apps/esp32_lvgl/src"

# Catalogue ID -> (PageId, 240x320 PageKind). None means a different
# owner, not permission to silently omit the entry from a product.
ENTRIES = {
    "map": ("Map", "Map"),
    "chat": ("Chat", "Chat"),
    "team": ("Team", "Team"),
    "contacts": ("Contacts", "Contacts"),
    "sky_plot": ("SkyPlot", "SkyPlot"),
    "network": (None, "Network"),
    "settings": ("Settings", "Settings"),
    "tracker": ("Tracker", "Tracker"),
    "walkie_talkie": ("WalkieTalkie", "Walkie"),
    "extensions": ("Extensions", "Extensions"),
    "energy_sweep": ("EnergySweep", "ProtocolProbe"),
    "sstv": ("Sstv", "Sstv"),
    "usb_mass_storage": (None, "UsbStorage"),
    "calculator": ("Calculator", None),
    "geocaching": ("Geocaching", None),
    "music": (None, None),
    "phone": (None, None),
    "sms": (None, None),
    "email": (None, None),
    "cellular": (None, None),
    "shutdown": (None, None),
}

catalog = (SHARED / "src/ui/app_catalog_builder.cpp").read_text(encoding="utf-8")
descriptors = re.findall(r'\b(s_\w+_app)\s*\(\s*"([^"]+)"', catalog)
aliases = re.findall(r'AppScreen&\s+(\w+)\s*=\s*(\w+);', catalog)
registrations = set(re.findall(r'\badd\(&(\w+)\)', catalog))
bound = set(registrations)
for alias, target in aliases:
    if alias in registrations:
        bound.add(target)

errors = []
actual = {key for name, key in descriptors if name in bound}
if actual != ENTRIES.keys():
    errors.append(f"Catalogue ID drift: {sorted(actual ^ ENTRIES.keys())}")
unknown = registrations - {name for name, _ in descriptors + aliases}
if unknown:
    errors.append(f"Unmapped registrations: {sorted(unknown)}")

manifest = (PRESENTATION / "include/ui_presentation/page/page_manifest.h").read_text(encoding="utf-8")
page_ids = set(re.findall(r"^\s*(\w+),", manifest.split("enum class PageId", 1)[1].split("}", 1)[0], re.M))
non_catalog = {"Dashboard", "Gps", "NodeStatus", "Diagnostics", "Calendar"}
expected = {page for page, _ in ENTRIES.values() if page} | non_catalog
if page_ids != expected:
    errors.append(f"PageId drift: {sorted(page_ids ^ expected)}")

# The manifest describes presentation support, not launcher visibility.
keys = {page: key for key, (page, _) in ENTRIES.items() if page}
keys.update(Dashboard="dashboard", Gps="gps", NodeStatus="node_status",
            Diagnostics="diagnostics", Calendar="calendar")
tables = (PRESENTATION / "src/page/page_manifest.cpp").read_text(encoding="utf-8")
pairs = set(re.findall(r'\{\s*PageId::(\w+),\s*"([^"]+)"', tables))
if pairs != set(keys.items()):
    errors.append(f"Presentation key drift: {sorted(pairs ^ set(keys.items()))}")

routes = {
    ESP / "esp32_lvgl_arduino_agenda.cpp": ("ui_open_app(&root.app)",),
    ESP / "esp32_lvgl_arduino_loop_runtime.cpp": ("reticulum_call_overlay::tick()", "arduino_agenda::tick()"),
    ESP / "esp32_lvgl_idf_app_facade_runtime.cpp": ("reticulum_call_overlay::tick()",),
    SHARED / "src/ui/widgets/reticulum_call_overlay.cpp": (
        "ui_app_panel()", "ui_present_interruption_app(", "ui_dismiss_interruption_app("),
    SHARED / "src/ui/menu/menu_layout.cpp": ("mark_app_panel(",),
    SHARED / "src/ui/tdeck_pro/text_shell.cpp": ("mark_app_panel(",),
}
for path, calls in routes.items():
    body = path.read_text(encoding="utf-8")
    for call in calls:
        if call not in body:
            errors.append(f"Review entry owner {path.name}: missing {call}")

# Traversal is allowed. A fixed child index must never identify an action.
pio = configparser.ConfigParser(interpolation=None, strict=False)
pio.read_string((ROOT / "platformio.ini").read_text(encoding="utf-8"))
ignored = set(pio.get("env", "lib_ignore", fallback="").split())
idf_sources = (ROOT / "builds/esp_idf/ESP_IDF_COMPONENT_SOURCES.cmake").read_text(encoding="utf-8")
linux_sources = (ROOT / "cmake/TrailMateLinuxSources.cmake").read_text(encoding="utf-8")
positional = re.compile(r"\blv_obj_get_child\s*\([^;]*?,\s*[+-]?\d+[uUlL]*\s*\)")
for module in (ROOT / "modules").glob("ui_*"):
    # Linux modules are outside this guard only when both ESP builds exclude them.
    marker = f"/modules/{module.name}/"
    if (module not in (SHARED, MONO, PRESENTATION) and module.name in ignored
            and marker in linux_sources and marker not in idf_sources):
        continue
    for tree in ("src", "include"):
        for path in (module / tree).rglob("*"):
            if path.suffix not in {".cpp", ".h", ".hpp", ".c", ".inc"}:
                continue
            body = path.read_text(encoding="utf-8")
            for match in positional.finditer(body):
                line = body.count("\n", 0, match.start()) + 1
                errors.append(f"{path.relative_to(ROOT)}:{line}: positional child lookup")

for path in (SHARED / "src/ui/screens").rglob("*components.cpp"):
    calls = re.findall(r"\bapp::(\w+)\s*\(", path.read_text(encoding="utf-8"))
    # Team binds its two service ports here. No other view should acquire services.
    allowed = ["teamFacade"] * 2 if path.name == "team_page_components.cpp" else []
    if calls != allowed:
        errors.append(f"Review component service boundary {path.name}: {calls}")

mono_header = (MONO / "include/ui/mono/screens/screen_240x320/screen_app.h").read_text(encoding="utf-8")
mono_dispatch = (MONO / "src/screens/screen_240x320/screen_app_dispatch.cpp").read_text(encoding="utf-8")
kinds = set(re.findall(r"^\s*(\w+),", mono_header.split("enum class PageKind", 1)[1].split("}", 1)[0], re.M))
expected = {kind for _, kind in ENTRIES.values() if kind}
for source, observed in (("PageKind", kinds), ("dispatch", set(re.findall(r"case PageKind::(\w+)", mono_dispatch)))):
    if observed != expected:
        errors.append(f"{source} drift: {sorted(observed ^ expected)}")
for key, kind in re.findall(r'ScreenApp\s+\w+\s*\(\s*"([^"]+)"[^;]*?PageKind::(\w+)', catalog):
    if ENTRIES.get(key, (None, None))[1] != kind:
        errors.append(f"Unexpected mono binding {key} -> {kind}")

for framework, profile in (("arduino", "PioDefault"), ("idf", "IdfDefault")):
    registry = (ESP / f"esp32_lvgl_{framework}_app_registry.cpp").read_text(encoding="utf-8")
    for marker in (f"CatalogProfile::{profile}", "app_catalog_builder::build(buildFeatureFlags())"):
        if marker not in registry:
            errors.append(f"{framework} registry no longer uses {marker}")
    if framework == "idf" and not re.search(r's_companion_app\s*\(\s*"c6_companion"', registry):
        errors.append("Missing IDF companion descriptor")
    if framework == "arduino" and "flags.calendar_app" not in registry:
        errors.append("Missing Arduino calendar injection")

injected = set(re.findall(r"add\(flags\.(\w+)", catalog))
if injected != {"calendar_app", "television_app", "fm_radio_app"}:
    errors.append(f"Review injected descriptors: {sorted(injected)}")
if errors:
    raise SystemExit("\n".join(errors))
print(f"ESP shared catalogue: {len(actual)} IDs, {len(injected)} injection slots, "
      f"{len(kinds)} mono kinds, {len(page_ids)} presentation page IDs")
