# Author a signed presentation

Choose a starting point for each supported profile. Keep all required routes, the exact profile and display, and the ten palette tokens. Use your own lower-case theme ID and three-part version. [The layout guide](layouts/README.md) describes the available slots. The installed package is data. It cannot install code, hide confirmation, replace command handlers or read arbitrary device files.

## Source contract

Use one UTF-8 JSON object per target. Duplicate keys, extra keys and misspelled fields fail validation, including inside `design`. All names and enum strings are case-sensitive. Use JSON integers for dimensions, percentages, counts and masks. Booleans and decimal fractions do not count as integers. Omit optional fields to inherit defaults. `null` does not select a default.

| Key | Required value |
| --- | --- |
| `theme` | External ID, 1–47 ASCII characters matching `[a-z][a-z0-9]*(?:[.-][a-z0-9]+)*`. Reserve `builtin.*` for firmware. Avoid the reserved first components `con`, `prn`, `aux`, `nul`, `com1`–`com9` and `lpt1`–`lpt9`. |
| `version` | Three unsigned decimal parts separated by periods, at most 23 characters in total. Use `1.0.0`. Leading zeroes in multi-digit parts, prefixes and suffixes are invalid. |
| `profile` | One string from the table below. It must match the CLI `--profile` argument. |
| `display` | Exact value from the target table. |
| `palette` | Object with all ten base colors. |
| `layouts` | Object with exactly one entry for each required route of this profile, keyed by route string. Use `"native"` for unchanged pages. |
| `alternate` | Object of complete replacement routes for the second layout. `{}` inherits all primary layouts. |
| `appearance` | Optional. Choose `"console"`, `"native"` or `"custom"` as described below. |
| `design` | Required only for `"custom"`. Every section is optional. `{}` selects all design defaults. |

| Wire ID | Profile | Display | Launcher columns × rows | Custom design |
| --- | --- | --- | --- | --- |
| 1 | `tdeck_full` | `rgb` | 1–4 × 2–4 | Yes |
| 2 | `twatch_compact` | `rgb` | 1–3 × 2–4 | No |
| 3 | `pager_compact_sx1262` | `rgb` | 1–6 × 2–4 | Yes |
| 4 | `pager_compact_lr1121` | `rgb` | 1–6 × 2–4 | Yes |
| 5 | `tdeck_pro_240x320_pcm512a` | `paper` | 1–3 × 2–6, max 4 rows with multiple columns | No |
| 6 | `tdeck_pro_240x320_a7682e` | `paper` | 1–3 × 2–6, max 4 rows with multiple columns | No |
| 7 | `tab5_touch` | `rgb` | 1–6 × 2–6 | Yes |
| 8 | `p4_tft_touch` | `rgb` | 1–6 × 2–6 | Yes |
| 9 | `p4_amoled_touch` | `rgb` | 1–6 × 2–6 | Yes |

`console` and `native` support all nine contracts. Watch S3 has no physical SD slot. Do not distribute one radio or display variant's package as another. Separate profiles can share the same ID and version. Generate and validate a separate archive for each target.

| Appearance | Selection | Artwork defaults | API |
| --- | --- | --- | --- |
| `console` | Omit both optional keys or specify `"appearance":"console"` alone. | Term | 3.0 |
| `native` | Specify `"appearance":"native"` alone. | Factory | 3.1 |
| `custom` | Specify `"design":{…}`. An explicit `"appearance":"custom"` is optional. | Term plus optional hero | 3.1, or 3.2 for interactive launchers or page interactions |

Appearance, layout and art are independent choices. For example, `appearance` set to `native` preserves the factory drawing style and still permits a custom launcher grid or another map toolbar order. A page value of `"native"` in `layouts` preserves the firmware arrangement of that one page. A custom appearance can still style it. The two variants share the same colors, artwork and chat settings. They can have different page layouts and launcher settings.

### Generate a complete minimal custom source

Run `python3 -B scripts/theme_sdk.py --out .codex-build/theme-sdk` from the repository root first. The following Python 3 program generates a complete T-Deck source from the exported SDK tables. It retains every mandatory route, including feature-gated pages. Save the generated JSON as the source of your release. There are no implicit route additions at pack time.

```python
import json
from pathlib import Path

sdk = Path(".codex-build/theme-sdk")
targets = json.loads((sdk / "targets.json").read_text(encoding="utf-8"))
routes = json.loads((sdk / "routes.json").read_text(encoding="utf-8"))
target = next(row for row in targets if row["profile"] == "tdeck_full")
names = {row["id"]: row["route"] for row in routes}
layouts = {names[uid]: "native" for uid in target["required_routes"]}
layouts["shell.dashboard"] = {
    "type": "grid", "columns": 2, "rows": 3, "gap": 4,
    "fixed": ["shell.status", "shell.notification"],
    "children": [{"slot": "shell.menu.items"}]
}
theme = {
    "theme": "example.ridge", "version": "1.0.0",
    "profile": target["profile"], "display": target["display"],
    "palette": {
        "canvas": "#0A1725", "panel": "#132D3B", "selected": "#254962",
        "rule": "#7398A4", "ink": "#FFFFFF", "muted": "#B8D3DA",
        "accent": "#92F3C3", "warning": "#FFDB72", "error": "#FF9898", "link": "#86DAFF"
    },
    "layouts": layouts, "alternate": {},
    "design": {
        "launcher": {"panel": "none", "decoration": "plain"},
        "surfaces": {
            "card": {"fill": "panel", "width": 0},
            "focus": {"fill": "selected", "width": 0},
            "pressed": {"fill": "accent", "width": 0}
        }
    }
}
out = Path(".codex-build/ridge/theme.json")
out.parent.mkdir(parents=True, exist_ok=True)
out.write_text(json.dumps(theme, indent=2), encoding="utf-8")
```

For a pure console version remove `design`. For a general-purpose native presentation remove `design` and add `"appearance":"native"`. For an exact factory replica start with the original palette and layouts as shown next.

## Reproduce the factory UI from an SD package

Copy `themes/factory/builtin.default/profiles/<profile>/theme.json`. Change only its `theme` and `version`. The source already declares `"appearance":"native"`. The compiler preserves native drawing and all original layout choices. The packer uses the full factory artwork by default. An independent package can still change the approved layouts and replace the artwork.

This example builds the T-Deck version from the repository root. Set `PRIVATE_PEM` and `PUBLIC_PEM` to an isolated test key pair outside the source and card directories. Use a new output directory. The [installation guide](README.md) covers firmware trust, selection and rollback.

```sh
python3 -B - <<'PY'
import json
from pathlib import Path
src = Path("themes/factory/builtin.default/profiles/tdeck_full/theme.json")
theme = json.loads(src.read_text(encoding="utf-8"))
theme.update(theme="example.original", version="1.0.0")
dst = Path(".codex-build/original/theme.json")
dst.parent.mkdir(parents=True, exist_ok=True)
dst.write_text(json.dumps(theme, indent=2), encoding="utf-8")
PY
python3 -B scripts/theme_bundle.py pack --profile tdeck_full \
  --source .codex-build/original/theme.json --private-key "$PRIVATE_PEM" \
  --out .codex-build/original/dist
python3 -B scripts/theme_bundle.py verify --profile tdeck_full \
  --archive .codex-build/original/dist/example.original-1.0.0-tdeck_full.tmt \
  --public-key "$PUBLIC_PEM"
```

Native packages support all nine profile contracts. Physical Watch S3 lacks removable storage. A native package retains the factory logo at 243 × 160. For a custom logo supply a 116,652-byte RGB565A8 `18.bin`. The packer splits it into eight 243 × 20 images named `18.bin`, `18-1.bin` through `18-7.bin`. You may instead supply individual tiles in this format. Never mix a full logo with extra tiles. Each installed file stays within 16 KiB.

## Compose a custom UI

Start with a copy of `themes/official/trailmate.term/profiles/tdeck_full/theme.json` to get explicit launcher grid tracks. Change the theme ID and version. Merge the following top-level keys into the copy, replacing its existing `appearance` value. Keep its `layouts`, `alternate` and palette. This example pairs a fixed illustration panel with horizontal cards. Its alternate uses the focused app icon and vertical cards.

```json
{
  "appearance": "custom",
  "design": {
    "colors": {
      "extra1": "#191850",
      "extra2": "#FFFFFF",
      "extra3": "#FFDB72",
      "extra4": "#254962"
    },
    "surfaces": {
      "panel": {"fill": "extra1", "ink": "extra2", "radius": 8},
      "card": {"fill": "extra4", "ink": "extra2", "radius": 12, "width": 1},
      "focus": {"fill": "extra3", "ink": "extra1", "stroke": "extra1", "width": 2},
      "incoming": {"fill": "extra4", "ink": "extra2"},
      "outgoing": {"fill": "extra1", "ink": "extra2", "stroke": "extra3", "sides": 8},
      "map": {"fill": "extra1", "ink": "extra2", "width": 1}
    },
    "launcher": {
      "panel": "right", "percent": 36, "art": "hero", "orientation": "row",
      "padding": 3, "decoration": "brackets", "meter": true, "dashboard": "hide", "icon": 28
    },
    "alternate_launcher": {
      "panel": "left", "art": "icon", "orientation": "column",
      "decoration": "book", "meter": false
    },
    "chat": {
      "padding_x": 8, "padding_y": 4, "gap": 3, "shape": "tail", "meta": "above",
      "align": "natural", "sender": "inverted", "avatar": "initial", "width": 76
    }
  }
}
```

Use `pack` with the new source and optionally `--images path/to/images`. Only the six standard color profiles support custom designs. These are T-Deck, both Pager radios, Tab5 and both P4 displays. Profile isolation and the SD selection lifecycle remain unchanged.

The optional `hero.bin` is a separate, fixed-size launcher illustration. Supply exactly 12,300 bytes with the same 12-byte header as a 64 × 64 SD icon, little-endian RGB565 pixels and a separate 8-bit alpha plane. If absent, the launcher can use the logo. Omitted numbered assets inherit Term artwork. Consult `assets.json` for geometry. A custom or console package uses the 90 × 59 SD logo.

## Palette and `design.colors`

In native color mode, the renderer translates exact base color values from `ui_theme.h` to your palette while preserving the original shapes and layout. The original amber is shared by selected surfaces and warning text. Use `selected` for the former and `warning` for the latter. Other literal colors and custom canvas drawing can remain unchanged. The factory and an external native release use the same mapping. Paper retains its binary ink policy.

Specify colors as strings with `#` followed by exactly six hexadecimal digits in RGB order. The ten `palette` keys are mandatory in every mode. Paper palettes accept only `#000000` and `#FFFFFF`. The four `design.colors` keys are optional in custom mode. Each missing key takes its own default.

| Index | Name | Role or default |
| --- | --- | --- |
| 0 | `canvas` | Root and page background, stepped chat cutouts |
| 1 | `panel` | General content background |
| 2 | `selected` | Selected background |
| 3 | `rule` | Dividers and borders |
| 4 | `ink` | Main foreground |
| 5 | `muted` | Secondary text |
| 6 | `accent` | Emphasis, indicators and cursor |
| 7 | `warning` | Caution and unverified status |
| 8 | `error` | Error status |
| 9 | `link` | Link text |
| 10 | `extra1` | `#000000` |
| 11 | `extra2` | `#FFFFFF` |
| 12 | `extra3` | `#333333` |
| 13 | `extra4` | `#DDDDDD` |

Test `ink` and `muted` against both `canvas` and `panel`. All four pairs must reach a relative luminance ratio of at least 4.5 to 1. Each resolved surface ink and fill must pass the same threshold, even when the screen is feature-gated. The ratio is `(lighter + 0.05) / (darker + 0.05)` using linearized sRGB luminance as implemented in [theme_profiles.py](../scripts/theme_profiles.py).

## `design.surfaces`

A surface maps a rendering role to a small set of style properties. Name the role and set only the properties that differ from the following defaults. A palette token and a surface may share a name. For example, `"surfaces":{"panel":{"fill":"selected"}}` gives generic panels the selected base color. Other surfaces that refer to the `panel` token keep their own base color.

| Surface | Where used | Fill | Stroke | Radius | Width |
| --- | --- | --- | --- | --- | --- |
| `panel` | General panels, launcher detail pane and ordinary chat chips | `panel` | `rule` | 8 | 0 |
| `card` | Launcher tiles and cards marked by page adapters | `panel` | `rule` | 8 | 1 |
| `focus` | Focus, selection, text selection and focus ornaments | `selected` | `accent` | 8 | 2 |
| `pressed` | Active press feedback | `accent` | `ink` | 8 | 2 |
| `bar` | Marked bars and chat source chips | `panel` | `rule` | 4 | 1 |
| `map` | Marked map controls, leaving geographic content under firmware control | `panel` | `rule` | 6 | 1 |
| `incoming` | Received message bubbles | `panel` | `rule` | 8 | 1 |
| `outgoing` | Sent and pending message bubbles | `selected` | `accent` | 8 | 1 |
| `unverified` | Unverified messages and caution chips | `panel` | `warning` | 8 | 2 |
| `failed` | Failed outgoing messages | `panel` | `error` | 8 | 2 |
| `header` | Headers marked by page adapters | `panel` | `rule` | 4 | 1 |

Each surface accepts exactly these optional fields.

| Field | Rule |
| --- | --- |
| `fill` | Background token name from the palette table. |
| `ink` | Text token name. When omitted, the compiler uses `ink` if it passes contrast. Otherwise it picks the highest-contrast available token, breaking ties by lowest index. If none passes, compilation fails. Explicit ink choices never change automatically. |
| `stroke` | Border token name. Check its visibility separately. |
| `radius` | 0–24 px. Zero requests square corners. Circles and shape-specific rendering can override this value. |
| `width` | 0–4 px. Zero suppresses the border. |
| `sides` | Integer mask 0–15, default 15. Add bottom 1, top 2, left 4 and right 8. For example 3 draws horizontal rules, 12 draws both vertical edges, 0 draws none. |

Reference tokens by name, never by numeric index or inline hex inside a surface. The renderer preserves transparent areas and semantic feedback. States such as warnings can retain special foreground colors. Review focus, warnings and edge contrast on the intended background in addition to the compiler checks.

## Page interaction

API 3.2 accepts one optional `interaction` string inside each of the thirty-four flow layouts below. Keep the required `type`, `gap`, `fixed` and `children` of that route. Use an explicit row or column instead of `"native"`. Omit the string for the normal page behavior. An omitted alternate page inherits the primary page. An explicit alternate page is a complete replacement. Choose independently per page and slot. There is no theme ID dispatch.

| Route | Choice 1 | Choice 2 | Choice 3 |
| --- | --- | --- | --- |
| `gps.sky_plot` | `inspect` selects a marker and updates a side readout | `scope` moves a reticle spatially | `signals` opens a signal table, up/down by row and left/right by page |
| `map.workspace` | `floating` expands a strip that stays open for repeated use | `palette` exposes a two-column tool grid | `rail` keeps a vertical control strip on the right |
| `chat.inbox` | `preview` opens one snippet and N cycles unread threads | `tiles` uses 1, 2 and 3 for All, Unread and Read | `ledger` jumps to first, largest and last unread with 1, 2 and 3 |
| `chat.conversation` | `thread` steps between messages | `cards` centers one message with a page count | `log` scrolls by text line |
| `settings.option_list` | `inspect` folds a focused value with Space or the status strip | `tiles` steps in two columns and pages with brackets or the footer | `ledger` focuses a numbered row for separate confirmation |
| `settings.filters` | `switcher` browses a horizontal strip with live preview | `tabs` uses two columns and remembers an option per category | `commands` numbers the currently available categories |
| `contacts.list` | `preview` uses R to locate the most recently heard peer | `tiles` uses the visible cell numbers and page controls | `ledger` switches between last activity and IDs with T |
| `contacts.detail` | `inspect` steps to another peer in place | `pages` switches identity and position | `commands` selects the map or actions |
| `team.status` | `preview` expands a roster | `tiles` turns between summary and roster | `ledger` opens a command rail |
| `team.members` | `preview` jumps to the leader with L | `tiles` uses N to cycle members heard within five minutes | `ledger` uses O for the oldest known observation |
| `team.member_detail` | `inspect` expands device information | `pages` switches member and device sections | `commands` unfolds the command rail |
| `network.status` | `preview` uses W to find a Web entry and return | `tiles` uses G to isolate the current service group | `ledger` uses X to switch between names and full addresses |
| `network.detail` | `reading` starts without tools and steps by part of a screen | `pages` turns a full viewport | `commands` steps one line with navigation shortcuts |
| `extensions.list` | `preview` uses R to skip blocked entries | `tiles` uses K to isolate the current package type | `ledger` uses S to compare archive sizes to the chosen package |
| `extensions.detail` | `inspect` scrolls continuous sections above the actions | `pages` turns sections with left/right or touch | `commands` keeps actions in a separate column |
| `chat.compose` | `focus` opens an action tray | `review` replaces the editor with a scrollable draft preview | `commands` keeps a numbered side column |
| `team.compose` | `focus` reveals team actions in place | `review` shows the text under the team name | `commands` adds the available auxiliary action to the column |
| `input.ime` | `inline` opens a single row | `palette` opens a compact grid | `shortcuts` accepts digit choices while open |
| `input.candidates` | `ribbon` scrolls one band of choices | `matrix` pages a two-dimensional set | `numbered` selects the displayed item by digit |
| `map.route_detail` | `inline` can keep both layers open | `atlas` changes tabs with left/right | `layers` selects elevation or photos with 1 or 2 |
| `gps.status` | `inspect` expands coordinates or satellites | `instruments` changes the instrument under a fixed fix indicator | `console` selects a live row with 1–6 |
| `tracker.status` | `inspect` shows one file and switches its detail with I | `shelf` browses two columns and opens file details | `commands` selects by number and focuses the recording action with R |
| `calculator.main` | `preview` evaluates the draft before confirmation | `banks` switches tools with B and keeps digits in place | `recall` restores the last confirmed expression with Up |
| `agenda.list` | `day` advances one day including empty dates | `week` steps by week and picks a day with 1–7 | `timeline` steps by calendar month and selects numbered entries |
| `node_info.summary` | `inspect` switches between identity with radio readings and position | `pages` steps through identity, link and position | `numbered` opens one of three sections with 1–3 |
| `music.player` | `transport` focuses pause and steps ten seconds with [ or ] | `shelf` opens the track picker with Q, without changing the playing track until selection | `jump` seeks to the start or quarter points with 0–3 |
| `geocaching.list` | `inspect` reads one site and opens its hint with C | `pages` turns four-site pages and retains the selected cell where possible | `commands` uses 1–3 for sources and 4–7 for opening, hints, first and last |
| `themes.activate` | `inspect` shows the request and checks the pending value with I | `pages` cycles through the review cards | `numbered` uses 1 to focus Cancel and 2 to focus Confirm |
| `themes.preview` | `inspect` switches between the current plan and requested change with I | `pages` pages between the candidate, next start and layout | `numbered` uses numbers to focus Back, Use theme and eligible removal |
| `themes.revert_builtin` | `inspect` inspects the planned change to Default before selecting it | `pages` compares the selected release and the boot plan | `numbered` uses 2 to focus Use Default |
| `protocol_probe.overview` | `inspect` expands the current observation without leaving the list | `pages` turns four-result pages while keeping the cell where possible | `numbered` jumps to observations 1–8 |
| `protocol_probe.detail` | `inspect` switches observations while reading | `pages` switches between profile and signal evidence | `numbered` uses 1 and 2 for fields and 3 to focus Review |
| `settings.option_detail` | `inspect` uses S to return to the checked choice or steps through GPS lines | `pages` moves by four choices or a GPS field group | `numbered` focuses choices or diagnostic lines by number |
| `settings.wifi_scan` | `inspect` uses S to return to the checked network | `pages` uses [ and ] to turn four-network pages | `numbered` uses 1–9 to focus a network without connecting |
| `input.secret` | `inline` keeps actions alongside the masked field | `review` steps through cursor positions without revealing text | `commands` focuses the numbered controls after leaving the field |
| `settings.editor` | `inline` uses Up and Down for the side actions | `review` steps through the draft before focusing Cancel | `commands` uses 0 for editing, 1 for Apply and 2 for Cancel |
| `settings.wifi_connect` | `inline` keeps the SSID beside its controls | `review` moves between SSID segments | `commands` numbers the field and the actions |
| `usb_storage.status` | `inspect` switches between status and guidance | `pages` turns between the two views | `numbered` selects a view with 1 or 2 |
| `walkie.status` | `inspect` focuses the frequency or live meter | `pages` turns the readout while keeping controls available | `numbered` uses 1 and 2 for readouts and 3 for monitor focus |
| `sstv.status` | `inspect` focuses the image or audio meter | `pages` turns between readouts | `numbered` uses 1 and 2 for readouts and 3 for receiver focus |

### Combine presentation and input

For `settings.option_detail` and `settings.wifi_scan`, choose `interaction` first. Add `"choice_layout": "tiles"` alongside `"interaction": "numbered"` on the same flow to get a two-column grid with numeric focus. Keep the exported children and required slots. The following choices are independent of the three input modes.

- `reference` pins the saved value above a short list. Tap the reference to return to it.
- `tiles` fits four choices in two rows. Up and Down move by a row.
- `list` maximizes the number of visible choices in one column.

With any view, `inspect` uses S to return to a saved value, `pages` steps four at a time with [ and ], and `numbered` focuses choices 1–9. The counter follows the movement step. An explicit selection still commits through the original handler. GPS diagnostic text uses only `interaction`. Omitting `choice_layout` retains the previous pairing in the order above. The field requires an explicit interaction on the same page. Look for `layout.choice_layout.routes` in the target SDK before using it. Older readers reject unknown widths. A replacement in `alternate` needs the entire page declaration.

Keep secrets out of theme data and screenshots. Digits in a text field always type. Numbered actions only move focus outside the field. USB guidance cannot start or stop storage. Readout navigation cannot transmit, toggle monitoring or start receiving. Keep native hold and release handling.

For a theme change, `themes.preview` and `themes.revert_builtin` choose the browsing behavior. Set `themes.activate` separately to stage both the primary action and the layout choice from Menu. Cancel starts focused. Use Enter or touch to approve the requested change. Closing the review preserves the boot choice. Navigation cannot install a release, bypass removal guards or read a candidate as the live theme. The installed firmware must support the requested mode. Older 3.2 readers reject a nonzero mode on an unknown route.

`protocol_probe.detail` only leads to the original confirmation. Focus alone cannot apply an observation. An incoming result must preserve the reviewed selection. `settings.wifi_scan` chooses from the existing scan and cannot change authentication. A network number moves focus. Activate separately. Never put credentials in the layout.

In `targets.json`, find the object with the exact `profile` and choose only from its `interaction_routes` map. The global table in `capabilities.json` combines all environments. Tab5 omits the calculator, music player and geocaching. A missing entry cannot be enabled by changing the JSON. A recording shortcut only focuses the control. Activation still requires a separate confirmation. The calculator clears recalled input with AC.

Use inbox controls inside the current search and channel. Navigation does not mark anything read. Unread threads stay newest first. A tie in backlog size selects the first match. If a live update empties the current tab, the view falls back to All. Keep the focused conversation by identity through updates. A background refresh must not dismiss Menu. Selecting an item and opening it are separate actions.

Settings categories and option rows can be mixed independently. M opens the category menu. Confirm the preview to enter that category, or cancel to return. Tabs remember a setting only for the page lifetime, subject to its continued availability. A category number opens a category. A row number moves focus. The control responsible for editing, applying and confirming remains the original setting. Test an environment that hides a category.

Contacts support S to search and X to clear. Unknown and future timestamps cannot win a recent-activity jump. Team shortcuts only select a member. The oldest-report shortcut shows the number of valid peer reports relative to roster size. A recent timestamp does not guarantee a live radio connection. Grouped package and node views must retain the source identity on activation. Returning from package details restores a type filter or comparison baseline using package identity. Discard settings that become ineligible after a refresh. A size delta compares archive bytes, not storage after installation. An unknown size cannot serve as the baseline. None of these options changes device compatibility, signatures or installation rules.

Chat and team are independent Editor routes. The latter applies to TEAM with peer zero. Preserve the nested Send and Cancel pair. Reversing the flow swaps the side column or the action row relative to the field. The firmware keeps the auxiliary action between Send and Cancel. Ctrl+Enter opens or leaves the chosen controls. In review, up/down scroll the draft. Escape returns to the same text and caret. In the command column 1, 2 and 0 focus Send, the available auxiliary action and Cancel. Confirm separately. The field accepts digits as text. A held voice button retains its press and release events. With no interaction specified, Ctrl+Enter keeps the existing send shortcut.

The input chooser applies to compatible IME toolbars. Password entry keeps the protected controls. Symbols and emoji use the candidate mode, including category selection. It does not change the Pinyin dictionary. Use Escape to dismiss and check that the caret is restored. Route tools require a loaded route. With both layers open, Escape closes the most recent one first. GPS presentation must preserve current values, including loss of fix.

Select each list and detail independently. With a hardware keyboard, use I in Contacts to inspect a peer and Enter to open actions. In Team, digits focus a command. Enter invokes the existing action, including any confirmation. In the Network reader, T toggles tools. In Extensions, Back receives focus before package actions. Inspect uses up/down to scroll and left/right for actions. Pages uses left/right to change sections and up/down for content and actions. Commands uses left/right to read and up/down to select actions. These are ordinary extension catalog views. Theme selection, install checks and device filtering remain separate firmware responsibilities. A theme cannot offer itself on an unsupported device.

For example, this is one complete Sky Plot entry inside `layouts` on T-Deck.

```json
"gps.sky_plot": {
  "type": "row", "interaction": "scope", "gap": 3,
  "fixed": ["gps.sky_plot.back"],
  "children": [
    {"group": ["gps.sky_plot.canvas", "gps.sky_plot.legend"]},
    {"slot": "gps.sky_plot.summary"}
  ]
}
```

Enter or press the wheel to switch between a plot and a table. Back closes the secondary view first. Wheel rotation moves one satellite per tick even in the table. A used satellite has a filled marker or a small mark before its table row. Missing signal strength is shown as `--`. Selection follows constellation and satellite ID across refreshes. U selects map tools. Escape dismisses them or leaves the fixed rail. Existing emergency, maintenance, message delivery and navigation handlers retain ownership of their actions.

Run the [same-palette regression](../tests/theme_parity/color/README.md) before describing any new interaction. Use `theme_author.py check` to inspect the reported `theme_api` per profile. The package must pass both slots, even on devices where only one is normally used.

## `design.launcher` and `design.alternate_launcher`

### Choose how the user finds an application

Run `python3 -B scripts/theme_author.py init --appearance custom --menu rail --profile tdeck_full --id example.strip --out .codex-build/strip`. Replace `rail` with any mode below. Omitting `--menu` keeps a 3.1 grid. For existing projects edit `layouts["shell.dashboard"]` and its optional full replacement in `alternate`. Keep `fixed`, `children` and `gap` as in the example above. Each mode uses the same app catalog, launch action, focus group and recovery path.

| Type | Example columns × rows | Interaction | Optional `meter` |
| --- | --- | --- | --- |
| `rail` | 3 × 1 | Slide horizontally or move left/right by one app. Up/down moves by the visible column count. A rightward drag from the leftmost 16 px can open the widget feed on supported boards. | Horizontal strip with the selected app marked |
| `pages` | 3 × 2 | Move left/right through the catalog. Up/down cycles within a column, skipping absent cells on the last page. Crossing the last visible row or swiping vertically moves a whole page. | One vertical mark per page |
| `list` | 1 × 4 | Scroll vertically or move up/down by one command. Left/right jumps by the number of visible rows. | The selected row shows its position and total |
| `grid` | 4 × 2 | Existing board navigation and scrolling, with an optional details pane. | Ten segments in the pane |

The three new modes use API 3.2 on custom color profiles only. Both `list` and `pages` require `panel: "none"`. A rail has exactly one row. Only the two Pager profiles allow up to eight columns on a rail. See `layout.dashboard.extension.limits_by_profile` in `capabilities.json` for board limits. The `book` decoration requires a grid or pages. Page jumps stop at the first or last item before wrapping. Firmware retains the widget shortcut at the left edge where supported. An encoder can still advance item by item. Themes cannot supply key handlers.

For a rail, keep `panel: "none"` for individual labels or set `"launcher":{"panel":"bottom","percent":48,"art":"none","meter":false}` in `design` for an icon strip with a single focused title below it. Use `top` to place the title above the icons. Both caption placements reserve an upper clock area, show the local date when available, suppress the diagnostics footer and indicate further scrolling with edge arrows. They require `art: "none"` and `meter: false` after inheritance. Check both variants. Keep focus and press feedback distinguishable without relying on individual labels.

Treat grid tracks as hit areas. For an uninterrupted surface set `surfaces.card.fill` to the same pigment as `surfaces.panel.fill`. Use `width: 0` on `card`, `focus` and `pressed` independently to remove their strokes. The launcher suppresses an inherited shadow and keyboard outline for a frameless state. A contrasting fill can still reveal every gap. Plain decoration removes corners, arrows and the book seam. Keep visible focus and press feedback. Shared focus and press recipes also affect controls on other pages. A design that uses frames can set each width to 1–4 and select sides as before.

For every route, describe the task, how focus enters, the primary control, the return destination and any action that must stay fixed. Compare the two variants with the same data. Record a change in grouping separately from a change in key behavior. Test a long label, an empty result, the last item, opening and returning, and loss of a required resource. The signed [launcher test](../tests/theme_parity/color/README.md) drives actual LVGL inputs.

Each launcher object supports the same nine optional fields. The primary launcher uses the defaults below. The alternate inherits each omitted field from the primary. To remove a primary focus panel on the alternate, set `"alternate_launcher":{"panel":"none"}`. The separate top-level `alternate` table changes page arrangements.

| Field | Default | Choices and effects |
| --- | --- | --- |
| `panel` | `none` | `none` uses the full area. On a grid, `left` and `right` reserve a fixed side panel for the app title, index and optional art. On a rail, `top` and `bottom` place the single focused title above or below the icons. |
| `percent` | 36 | 24–48 percent of the available width for the grid details panel or of the available height for the rail clock area (at least 64 px). |
| `art` | `none` | `none` displays text, `icon` follows the focused app, `logo` uses ID 18, `hero` uses the shared `hero.bin` or falls back to the logo if absent. Requires a visible panel. |
| `orientation` | `auto` | `auto` follows the card layout, `row` places the icon beside the caption and `column` stacks them. |
| `padding` | 3 | 0–8 px inside the card. The renderer may reduce padding to fit text and icon. |
| `decoration` | `plain` | `plain` leaves the focus surface undecorated, `brackets` draws four corners, `book` draws a bookmark and can add a gutter, `pointer` adds a leading arrow. |
| `meter` | `false` | JSON `true` enables the mode-specific indicator above. Only visible applications count. |
| `dashboard` | `auto` | Controls the right widget dock on wide displays. `auto` follows board defaults, `hide` removes the dock and `show` requests it if supported with at least 304 px available. T-Deck and Pager retain their swipe-in feed. |
| `icon` | 0 | 0 chooses the card's automatic icon size. 16–64 specifies a maximum size in pixels. The original binary image geometry stays unchanged. |

### Fit rules

Use an explicit `shell.dashboard` grid for the fixed panel or the book gutter. Native grid tracks still accept custom card orientation, opaque fill and the requested icon cap. For a two-page book effect use an even number of columns. The grid gap can rise to 6 px to fit the gutter.

To protect the caption, the renderer uses a row when the card height falls below one caption line plus 20 px. Otherwise, cards narrower than 84 px stack the icon and caption. These two fit rules take precedence over the requested orientation.

Panel width is based on the space remaining after grid padding and inter-column gaps. The panel reserves at least 106 px for `logo` or `hero` and at least 76 px otherwise. It disappears if the grid would have less than 54 px per column. Reduce the column count first when the panel is missing. The logo needs enough space for its full 90 × 59 image. Hero and icon can scale to fit. The widget dashboard is a separate area, subject to the board, available memory and room for the widgets. These fit decisions preserve app availability and the existing focus and scroll handlers.

## `design.chat`

These settings apply to the standard color conversation view and are shared across both layout variants. They do not modify delivery state, reorder messages or change the action behind an existing control.

| Field | Default | Choices and effects |
| --- | --- | --- |
| `padding_x` | 6 | 0–12 px of horizontal bubble padding. The renderer reserves room for the widest message-state border. |
| `padding_y` | 4 | 0–10 px of vertical bubble padding. |
| `gap` | 3 | 0–8 px between message rows and between stacked bubble contents. |
| `shape` | `plain` | `plain` follows the bubble surface, `stepped` squares the corners and cuts out small steps, `tail` adds a triangular side marker pointing left for incoming and right for outgoing. |
| `meta` | `natural` | `natural` follows the existing order. `above` puts metadata first and `below` moves it after the content. The current natural order already starts with metadata. |
| `align` | `natural` | `natural` keeps the native alignment. `left`, `right` and `center` align text and metadata inside the bubble. Message direction still determines which side owns the bubble. |
| `sender` | `normal` | `normal` uses the panel colors for the sender chip, `inverted` swaps its ink and fill, `accent` uses the focus surface. The unverified role takes priority over accent. |
| `avatar` | `none` | `none` shows no initial, `initial` adds a round chip using the first UTF-8 character of the sender name. The name stays visible. |
| `width` | 80 | 55–94 percent maximum bubble width, also limited by the available content area. |

Check the longest names, top and bottom metadata, wrapped text, voice messages and a pending-to-failed transition. Color changes must keep failure, verification and volatile-storage warnings readable.

## Replace art without a GUI

Export `assets.json` with the SDK. Each entry maps one numeric ID to a name and two sets of geometry. Choose `factory` for native and `sd` for console or custom. Replace any subset using a flat `--images` directory of regular files named `1.bin` through `40.bin`. For instance, `8.bin` replaces Chat and `30.bin` replaces Settings. Keep the exact target geometry. The same graphic can appear in several places. Exclude thumbnails, nested directories, links, unconverted image files and other metadata from this directory. The packer regenerates and signs the asset index.

Each binary is `12 + 3 × width × height` bytes. Use the 12 bytes from `header_hex` followed by a row-major plane of little-endian RGB565 values and then a row-major plane of alpha bytes, 0 transparent through 255 opaque. The first pixel is at top left. There is no extra row padding. Only a full native source logo can exceed the 16 KiB file limit. For a pre-split native logo use `243 × 20` for each tile header. Custom `hero.bin` has its own descriptor at `capabilities.json → design.hero`.

The following code generates an original diamond as a hero and replaces the Chat icon using the same drawing in another color. It uses only the Python standard library. The helper accepts any function that returns four 8-bit channels for the given pixel coordinates.

```python
from pathlib import Path
import struct

def rgb565a8(width, height, pixel):
    raw = bytearray(struct.pack("<BBHHHHH", 0x19, 0x14, 0, width, height, width * 2, 0))
    alpha = bytearray()
    for y in range(height):
        for x in range(width):
            r, g, b, a = pixel(x, y)
            color = (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)
            raw.extend(struct.pack("<H", color))
            alpha.append(a)
    return bytes(raw + alpha)

images = Path(".codex-build/ridge/images")
images.mkdir(parents=True, exist_ok=True)
for name, color in [("hero.bin", (255, 219, 114)), ("8.bin", (146, 243, 195))]:
    def diamond(x, y):
        d = abs(2 * x - 63) + abs(2 * y - 63)
        return (*color, 255 if d < 12 or 38 <= d <= 58 else 0)
    (images / name).write_bytes(rgb565a8(64, 64, diamond))
```

To use the illustration, select a grid and set `design.launcher.panel` to `"left"` or `"right"` and `design.launcher.art` to `"hero"`. A hero included with `"art":"icon"` still consumes its full storage budget. Omit it if neither variant uses it.

```sh
python3 -B scripts/theme_bundle.py pack --profile tdeck_full \
  --source .codex-build/ridge/theme.json --images .codex-build/ridge/images \
  --private-key "$PRIVATE_PEM" --out .codex-build/ridge/dist
python3 -B scripts/theme_bundle.py verify --profile tdeck_full \
  --archive .codex-build/ridge/dist/example.ridge-1.0.0-tdeck_full.tmt \
  --public-key "$PUBLIC_PEM"
```

## Make a verified release available on SD

Use the host to put a verified release on the card before the user installs it from Extensions. Set `SD_ROOT` to the card root or a temporary directory for a host test. The following commands use the Ridge package from above.

```sh
python3 -B scripts/theme_bundle.py offer --profile tdeck_full \
  --archive .codex-build/ridge/dist/example.ridge-1.0.0-tdeck_full.tmt \
  --public-key "$PUBLIC_PEM" --sd "$SD_ROOT"
python3 -B scripts/theme_bundle.py list --profile tdeck_full --sd "$SD_ROOT"
```

The device reads verified, expanded payloads. Copying a loose `.tmt` file to a card does not register it. The host verifies the archive and stages its signed components before it publishes a profile-local catalog entry. Available and installed versions share the same capacity of 8 rows on profiles 1–6 or 16 rows on profiles 7–9. The host reports the initial status as `available`.

In Extensions, select the available version and confirm installation. The device verifies the signed receipt, layout and assets, then updates the inactive catalog snapshot and checks the result. Installation leaves the current appearance unchanged. Select a variant separately and restart to activate it. A busy card can prevent confirmation. Reopen the list to check the recorded state before retrying.

To uninstall an active, pending or previous version, restore the factory selection and restart first. This clears the selection and rollback references and releases the mounted files. Device uninstall returns a version to the available list, keeping its files for offline reinstallation. To reclaim the files and catalog slot, use the host `uninstall` command with the same signed archive and public key. The existing host `install` command can also install the signed release directly.

## Compatibility and verification

Without `appearance` or `design`, external sources retain the previous console path and TMTB v2 bytes. `appearance: "console"` selects this explicitly. Supplying `design` implies `custom`, and `custom` requires a design object. Native and console exclude the design block and hero.

The SDK keeps `capability_contract=3.0` and the route digest. Read `supported_theme_apis`, `appearance`, `layout.dashboard`, `layout.interaction` and `layout.choice_layout` in `capabilities.json`. The top-level `theme_api` and `formats` describe the baseline. TMIX v2 stores each entry's API version. Console uses 3.0 with TMRA 1. Native and classic custom use 3.1 with TMRA 2. When either resolved dashboard selects rail, list or pages, or any supported page specifies an interaction, custom uses 3.2 with TMRA 3 and TMTB v4. Both variants are validated. Older readers skip unsupported entries. The firmware factory records retain their original TMTB v2 encoding.

Native and custom records have an 80-byte TMTB v3 or v4 header and one 12-byte entry per target route. Byte 6 is 0 for native and 1 for custom. The dashboard layout stores columns, rows, gap and flags in four bytes per variant. Flags are 8 for grid, 16 for rail, 24 for list and 32 for pages. Native layout uses four zero bytes. Only custom records append TMD1 after the complete route directory. The signed receipt covers the whole file. Integers below occupy one byte each unless specified. Enum values start at zero in the order published in the SDK. Use `design.wire_order` and the `surfaces` list for encoding order, independent of JSON key sorting.

| Offset from TMD1 | Length | Contents |
| --- | --- | --- |
| 0 | 4 | ASCII `TMD1` |
| 4 | 1 | Hero present flag, 0 or 1 |
| 5 | 12 | Four RGB triples in extra-color order |
| 17 | 66 | Eleven surfaces, each `fill, ink, stroke, radius, width, sides` |
| 83 | 9 | Chat fields in table order |
| 92 | 9 | Primary launcher in table order |
| 101 | 9 | Resolved alternate launcher in the same order |
| 110 | 0 or 12,300 | Optional hero including header |

The entire `theme.tmb` must fit in 16,384 bytes. The hero is contained in that file. A normal package has 47 members. A native package has 54 because of the extra logo tiles. The asset index stores ID 18 once for the native logo, width 243, height 160, stride 486 and total size 116,736 bytes. Its checksum and digest cover all eight complete tiles in order, including each header. All archives use the canonical stored ZIP format and must fit in 512 KiB. Use the packer to generate them.

Verify the resulting archive against its intended target and trusted public key. Check that verification against a different target fails. Exercise both variants and a card with at least one earlier console release. A successful host verification checks package structure, signatures and compatibility. Device display, latency, power and peak memory still require separate measurement.

Run `python3 -B scripts/theme_sdk.py --out .codex-build/theme-sdk` and inspect `capabilities.json` under `appearance` and `design` for the machine-readable vocabulary. Run `python3 -B -m unittest discover -s tests/theme_bundle` to exercise signed installation, invalid inputs and cross-profile isolation.
