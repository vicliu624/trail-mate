"""Check the review against current header fields and rendered artifacts."""
from pathlib import Path
import re
from PIL import Image
from catalog import PAGES

root = Path(__file__).resolve().parents[2]
source = (root / "modules/radio_aprs_contracts/include/radio_aprs/aprs_settings.h").read_text()
keys = {i["key"] for p in PAGES.values() for i in p["items"] if "key" in i}
prefixes = {
    "Settings": [""], "PositionSettings": ["position"],
    "StoredLocation": ["position.manual"] + [f"position.saved[{i}].location" for i in range(10)],
    "SavedPosition": [f"position.saved[{i}]" for i in range(10)],
    "BeaconSettings": ["beacon"], "SmartBeaconProfile": [f"beacon.smart_profiles[{i}]" for i in range(3)],
    "MessageSettings": ["messages"], "InternetSettings": ["internet"],
    "PresentationSettings": ["presentation"], "NotificationSettings": ["notifications"],
    "Path": ["beacon.path", "messages.path"],
}
checked = 0
for struct, paths in prefixes.items():
    body = re.search(r"struct " + struct + r"\s*\{(.*?)\n\};", source, re.S).group(1)
    fields = re.findall(r"^\s*(?:std::array<[^\n]+>|[\w:]+)\s+(\w+)\s*(?:=|\{|;)", body, re.M)
    assert fields, struct
    for field in fields:
        if field == "schema_version":
            continue  # Internal persistence metadata, not an editable setting.
        for prefix in paths:
            path = (prefix + "." if prefix else "") + field
            assert any(k == path or k.startswith(path + ".") or k.startswith(path + "[") for k in keys), path
            checked += 1
for prefix, count in [("symbols",4),("position.saved",10),("beacon.smart_profiles",3),("beacon.status",5),("beacon.path.via",8),("messages.path.via",8),("messages.group_addressees",5),("messages.bulletin_groups",8)]:
    assert {int(re.match(re.escape(prefix)+r"\[(\d+)\]",k).group(1)) for k in keys if re.match(re.escape(prefix)+r"\[(\d+)\]",k)} == set(range(count)), prefix
output = root / "docs/images/cardputerzero/aprs-review"
captures = 0
for key, page in PAGES.items():
    for start in range(0,len(page["items"]),4):
        with Image.open(output/f"settings-{key}-{start//4}.png") as image:
            assert image.size == (320,170)
        captures += 1
assert 'contacts_node_card_view.h' in (root/'tools/aprs_ui_review/render.cpp').read_text()
assert 'More: Position, Beacon, Alerts' not in (root/'tools/aprs_ui_review/render.cpp').read_text()
print(f"PASS: {checked} header field/prefix checks; every array slot; {captures} native 320x170 settings captures; current Contacts card reused.")
