"""Freeze the reviewed settings tree as a compiled production catalog."""
from pathlib import Path
import json
from catalog import PAGES

root = Path(__file__).resolve().parents[2]
q = lambda value: json.dumps(value, ensure_ascii=True)
lines = ["// Generated from the approved APRS review catalog. No runtime Python dependency.", "const SettingsPage pages[] = {"]
for key, page in PAGES.items():
    if key in ["settings", "categories"]:
        continue
    parent = page["parent"] if page["parent"] not in ["settings", "categories"] else ""
    lines.append(f"{{{q(key)}, {q(page['title'])}, {q(parent)}}},")
lines.append("};\nconst SettingField fields[] = {")
for page_id, page in PAGES.items():
    if page_id in ["settings", "categories"]:
        continue
    for field in page["items"]:
        key = field.get("key", "")
        external = key.startswith("radio.")
        target = field.get("target", "")
        readonly = field.get("locked", False) or field["kind"] == "info"
        if key and not external:
            read = f"[](const Settings& s) {{ return get(s.{key}); }}"
            write = "nullptr" if readonly else f"[](Settings& s, std::string_view v) {{ return set(s.{key}, v); }}"
        else:
            read = write = "nullptr"
        values = [q(page_id), q(field["label"]), q(key), q(field["kind"]), q(target), q("\n".join(field.get("options", []))), str(readonly).lower(), read, write]
        lines.append("{" + ", ".join(values) + "},")
lines.append("};")
destination = root / "modules/core_aprs/src/settings_catalog.inc"
destination.write_text("\n".join(lines) + "\n", encoding="utf-8")
print(destination)
