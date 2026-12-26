"""Extract project-owned aprs-weave A8 artwork for the standalone review only."""
from pathlib import Path
import hashlib
import json
import re
from PIL import Image

root = Path(__file__).resolve().parents[2]
weave = root.parent / "aprs-weave"
art_path = weave / "src/protocol/symbol_art.cpp"
metadata_path = weave / "src/protocol/symbol_names.hpp"
source = art_path.read_text()
metadata = metadata_path.read_text()
arrays = dict(re.findall(r"const std::uint8_t (\w+)\[576\]=\{([\d,]+)\};", source))
entries = re.findall(r'\{("(?:[^"\\]|\\.)*")\[0\],("(?:[^"\\]|\\.)*")\[0\],(\w+)\}', source)
assert len(entries) == 151
tables = {}
for name in ["primary", "alternate"]:
    values = re.search(name + r"_symbol_names\[94\]=\{(.*?)\};", metadata, re.S).group(1)
    tables[name] = [json.loads(s) for s in re.findall(r'"(?:[^"\\]|\\.)*"', values)]
    assert len(tables[name]) == 94
header = ["// Generated from aprs-weave project-owned A8 pixels. Review only.", "#pragma once", "#include <cstdint>", "namespace review_symbols {"]
for name, values in arrays.items():
    assert len(values.split(",")) == 576
    header.append(f"inline const std::uint8_t {name}[576] = {{{values}}};")
header.append("struct Art { char table; char code; const std::uint8_t* alpha; const char* name; };\ninline const Art entries[] = {")
lookup = {(json.loads(t),json.loads(c)):name for t,c,name in entries}
symbol_rows = []
for table, names in [("/",tables["primary"]),("\\",tables["alternate"])]:
    for i, name in enumerate(names):
        code = chr(33+i)
        pixels = lookup.get((table,code), "nullptr")
        header.append(f"{{{ord(table)}, {ord(code)}, {pixels}, {json.dumps(name)}}},")
        symbol_rows.append(dict(table=table, code=code, name=name, assigned=pixels != "nullptr"))
header.append(f'{{89,89,{lookup[("Y","Y")]},"Yaesu radio"}},\n}};\n}}')
build = root / ".codex-build/aprs-ui-review"
build.mkdir(parents=True,exist_ok=True)
(build/"symbol_art_review.h").write_text("\n".join(header),encoding="utf-8")
output = root/"docs/images/cardputerzero/aprs-review"
output.mkdir(parents=True,exist_ok=True)
(output/"symbol-catalog.js").write_text("window.REVIEW_SYMBOLS="+json.dumps(symbol_rows)+";",encoding="utf-8")
icons = output / "symbol-icons"
icons.mkdir(exist_ok=True)
for i, (table, code) in enumerate([(r["table"],r["code"]) for r in symbol_rows]+[("Y","Y")]):
    name = lookup.get((table,code))
    if not name:
        continue
    alpha = bytes(map(int,arrays[name].split(',')))
    image = Image.new("RGBA",(24,24),(36,91,80,255))
    image.putalpha(Image.frombytes("L",(24,24),alpha))
    image.save(icons/f"{i}.png")
(output/"symbol-art-provenance.json").write_text(json.dumps({
    "source":"aprs-weave/src/protocol/symbol_art.cpp", "sha256":hashlib.sha256(art_path.read_bytes()).hexdigest(),
    "metadata_sha256":hashlib.sha256(metadata_path.read_bytes()).hexdigest(), "explicit_mappings":len(entries),
    "unique_masks":len(arrays), "pixel_dimensions":[24,24], "format":"A8", "resampled":False,
    "scope":"Review only. Pixels copied unchanged; native LVGL recolor and overlay badge match Trail Mate palette."
},indent=2),encoding="utf-8")
print(f"Imported {len(entries)} mappings / {len(arrays)} unchanged 24x24 masks")
