"""Assemble LVGL review captures; no product state or radio connection."""
from pathlib import Path
from html import escape
from PIL import Image, ImageDraw, ImageFont
from catalog import export
import json
import shutil

root = Path(__file__).resolve().parents[2]
output = root / "docs/images/cardputerzero/aprs-review"
catalog = export(output)
for source in ["review_model.js", "interaction.js", "interaction.html"]:
    shutil.copyfile(Path(__file__).parent / source, output / source)
(output / "catalog.js").write_text("window.REVIEW_CATALOG=" + json.dumps(catalog) + ";", encoding="utf-8")
scenes = [
    ("01-extensions", "Extensions / radio adapters"),
    ("02-radio-disabled", "UV-K10 Pro / disabled"),
    ("03-radio-receiving", "UV-K10 Pro / receiving (sample)"),
    ("settings-aprs-0", "Settings / APRS categories (1/2)"),
    ("05-messages", "Messages / APRS and mesh"),
    ("06-conversation", "Conversation / provenance and draft"),
    ("07-contacts", "Contacts / existing node card + APRS"),
    ("08-map", "Map / sample station sources"),
    ("09-diagnostics", "Diagnostics / sample notification"),
]
font_path = Path("C:/Windows/Fonts/segoeui.ttf")
font = ImageFont.truetype(str(font_path), 22) if font_path.exists() else ImageFont.load_default(size=22)
small = ImageFont.truetype(str(font_path), 18) if font_path.exists() else ImageFont.load_default(size=18)
sheet = Image.new("RGB", (2040, 1310), "#f4f1eb")
draw = ImageDraw.Draw(sheet)
draw.text((30, 16), "TRAIL MATE / CARDPUTER ZERO / APRS UI REVIEW", font=font, fill="#493e30")
draw.text((30, 49), "320 x 170 LVGL renders at 2x. Fixtures only; no live radio or product integration.", font=small, fill="#796c5a")
cards = []
for index, (name, title) in enumerate(scenes):
    source = Image.open(output / f"{name}.png").convert("RGB")
    assert source.size == (320, 170), (name, source.size)
    x, y = 30 + (index % 3) * 670, 105 + (index // 3) * 400
    draw.text((x, y), title, font=font, fill="#493e30")
    sheet.paste(source.resize((640, 340), Image.Resampling.NEAREST), (x, y + 37))
    cards.append(f'<figure><figcaption>{escape(title)}</figcaption><a href="{name}.png"><img width="640" height="340" src="{name}.png" alt="{escape(title)}"></a></figure>')
sheet.save(output / "overview.png")
html = '''<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Cardputer Zero APRS UI review</title>
<style>body{background:#f4f1eb;color:#493e30;font:16px system-ui;margin:24px}h1{font-size:24px}p{max-width:900px;line-height:1.6}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(340px,640px));gap:24px}figure{margin:0}figcaption{margin:0 0 10px}img{width:100%;height:auto;image-rendering:pixelated;box-shadow:0 0 0 1px #dbcdb7}a{color:inherit}</style>
<h1>Trail Mate / Cardputer Zero / APRS UI review</h1>
<p>Revised review: Contacts now reuses the existing node-card component. All draft APRS settings and array slots appear below; no missing subpage placeholders. Native 320 x 170 LVGL renders displayed at 2x. All populated state is fixture data, not integrated APRS functionality.</p>
<p><a href="interaction.html">Open keyboard/click interaction preview</a> · <a href="#all-settings">All settings pages</a></p>
<div class="grid">''' + "\n".join(cards) + "</div><h2 id='all-settings'>Complete settings catalog</h2>"
for key, data in catalog.items():
    html += f'<h3>{escape(data["title"])}</h3><p>{escape(data["note"])}</p><div class="grid">'
    for start in range(0, len(data["items"]), 4):
        name = f"settings-{key}-{start // 4}"
        image = Image.open(output / f"{name}.png")
        assert image.size == (320, 170)
        labels = ", ".join(i["label"] for i in data["items"][start:start+4])
        html += f'<figure><figcaption>{escape(labels)}</figcaption><a href="{name}.png"><img width="640" height="340" loading="lazy" src="{name}.png" alt="{escape(labels)}"></a></figure>'
    html += '</div>'
html += '</html>'
(output / "index.html").write_text(html.replace('</html>', '<p><a href="symbols.html">APRS symbols: card, map, presets and both complete tables</a></p></html>'), encoding="utf-8")

symbol_scenes = [
    ("07-contacts", "Contacts / Person /["),
    ("symbols-contact-bike", "Contacts / Bicycle /b"),
    ("symbols-node-info", "Node info / callsign and provenance"),
    ("symbols-contact-radio", "Contacts / Yaesu radio YY"),
    ("symbols-contact-overlay", "Contacts / Overlay A>"),
    ("08-map", "Map / actual 24 px symbols"),
    ("symbols-presets", "Settings / four visual presets"),
    ("symbols-primary-14", "Symbol browser / Primary"),
    ("symbols-overlay-detail", "Symbol preview / overlay"),
]
symbol_sheet = Image.new("RGB", (2040,1310), "#f4f1eb")
sy = ImageDraw.Draw(symbol_sheet)
sy.text((30,16), "CARDPUTER ZERO / ACTUAL APRS SYMBOL ART / VISUAL REVIEW",font=font,fill="#493e30")
sy.text((30,49), "Native 24 x 24 A8 artwork; 320 x 170 LVGL screens at 2x. Fixtures only.",font=small,fill="#796c5a")
symbol_cards=[]
for index,(name,title) in enumerate(symbol_scenes):
    x,y=30+index%3*670,105+index//3*400
    sy.text((x,y),title,font=font,fill="#493e30")
    symbol_sheet.paste(Image.open(output/f"{name}.png").resize((640,340),Image.Resampling.NEAREST),(x,y+37))
    symbol_cards.append(f'<figure><figcaption>{escape(title)}</figcaption><a href="{name}.png"><img src="{name}.png" width="640" height="340"></a></figure>')
symbol_sheet.save(output/"symbols-overview.png")
symbol_html='''<!doctype html><html lang="en"><meta charset="utf-8"><title>Cardputer Zero APRS symbols</title><style>body{background:#f4f1eb;color:#493e30;font:16px system-ui;margin:24px}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(340px,640px));gap:24px}figure{margin:0}figcaption{margin-bottom:10px}img{width:100%;height:auto;image-rendering:pixelated}a{color:#795018}</style><h1>Cardputer Zero / APRS symbols</h1><p>Unchanged 24x24 project-owned alpha masks from aprs-weave. Native 320x170 LVGL screens shown at 2x. Click any screen for native pixels. Card layouts reuse the existing component. Map coordinates and station identities are fixtures. Map has no callsign labels; open Node info for identity, origin and last-heard details.</p><p><a href="index.html">All UI pages</a> · <a href="interaction.html">Interaction preview / Settings / Symbol presets</a></p><div class="grid">'''+''.join(symbol_cards)+'<figure><figcaption>Contacts / Car /&gt;</figcaption><a href="symbols-contact-car.png"><img src="symbols-contact-car.png" width="640" height="340"></a></figure></div>'
for table in ['primary','alternate']:
    symbol_html+=f'<h2>{table.title()} / all 94 slots</h2><div class="grid">'
    for part in range(24):
        name=f'symbols-{table}-{part}'
        symbol_html+=f'<figure><figcaption>Page {part+1}/24</figcaption><a href="{name}.png"><img loading="lazy" src="{name}.png" width="640" height="340"></a></figure>'
    symbol_html+='</div>'
(output/'symbols.html').write_text(symbol_html+'</html>',encoding='utf-8')

selection = ["settings-aprs-0", "settings-aprs-1", "settings-identity-0", "settings-position-0", "settings-beacon-0", "settings-beacon-1", "settings-smart-0-0", "settings-messages-0", "settings-alerts-1", "settings-display-1", "settings-saved-0-0", "settings-internet-0"]
settings_sheet = Image.new("RGB", (2040, 1710), "#f4f1eb")
sd = ImageDraw.Draw(settings_sheet)
sd.text((30, 16), "CARDPUTER ZERO / SETTINGS STRUCTURE (SELECTED SCREENS)", font=font, fill="#493e30")
sd.text((30, 49), "Complete 33-page catalog and every array slot: open index.html. Fixtures only.", font=small, fill="#796c5a")
for index, name in enumerate(selection):
    x, y = 30 + index % 3 * 670, 105 + index // 3 * 400
    sd.text((x,y), name.removeprefix("settings-"), font=font, fill="#493e30")
    settings_sheet.paste(Image.open(output/f"{name}.png").resize((640,340),Image.Resampling.NEAREST),(x,y+37))
settings_sheet.save(output/"settings-overview.png")

rows=[]
for data in catalog.values():
    for item in data["items"]:
        if "key" in item:
            rows.append(f'| `{item["key"]}` | {data["title"]} | {item["label"]} | {"Read-only" if item["locked"] or item["kind"] == "info" else item["kind"]} |')
(output/"settings-coverage.md").write_text("# APRS settings review coverage\n\nEvery row is available in the interactive preview and native LVGL captures.\nSchema versions and derived storage counts are implementation metadata, not user settings.\nRadio peer selection encapsulates address, address type and selected state.\nExisting product settings are unchanged; the catalog only samples their Profile page.\n\n| Contract field | Page | Control | Behavior |\n| --- | --- | --- | --- |\n"+"\n".join(rows)+"\n",encoding="utf-8")
print(output / "overview.png")
print(output / "index.html")
