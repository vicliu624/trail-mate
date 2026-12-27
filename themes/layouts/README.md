# Authoring an offline page layout

Start from the [T-Deck Term source](../official/trailmate.term/profiles/tdeck_full/theme.json). The profile fixes the display, available routes and input model. Edit the profile's `layouts` and `alternate` objects. Leave [routes.json](routes.json) alone when authoring a theme. It describes the firmware contract.

## Try a change

In `layouts`, replace the value of `shell.dashboard` with the following object to get one column of four command rows. The launcher will still use the selected application catalogue, focus and scroll handlers. The alternate in the supplied T-Deck profile retains its own three-column grid.

```json
{
  "type": "grid",
  "columns": 1,
  "rows": 4,
  "gap": 3,
  "fixed": ["shell.status", "shell.notification"],
  "children": [{"slot": "shell.menu.items"}]
}
```

The following `chat.compose` layout puts the actions above the editor and keeps Send first. Switch the two inner children to move Cancel first. Moving a button never changes its handler.

```json
{
  "type": "column",
  "gap": 4,
  "fixed": ["chat.compose.title", "chat.compose.delivery_status"],
  "children": [
    {"type": "row", "children": [
      {"slot": "chat.compose.send"},
      {"slot": "chat.compose.cancel"}
    ]},
    {"slot": "chat.compose.editor"}
  ]
}
```

Both changes were signed as `ridge.night` 1.0.0 and installed alongside Term on a shared nine-profile card. The same host executable rendered the factory theme, Term and the new release. The firmware file stayed byte-identical.

![One-column launcher](../previews/author-launcher.png) ![Send before Cancel, above the editor](../previews/author-compose.png)

Validate in the repository root. The first command checks registry drift, the second writes both compiled T-Deck records, and the last command checks all shipped profiles without writing output.

```sh
python -B scripts/theme_layout.py
python -B scripts/theme_profiles.py --profile tdeck_full --out .codex-build/layout-preview
python -B scripts/theme_profiles.py
```

Use the [signing and installation guide](../README.md) to pack the new JSON with its own ID and semantic version. A compatible release needs a new signature. A changed firmware contract or factory tree needs a new device build. Each profile gets its own package, catalog, selection and rollback state. An installed variant takes effect at the next restart.

## What can move

Every route in the selected profile must appear exactly once in `layouts`. The string `"native"` uses the existing firmware arrangement. Every other value must match the route's allowed structure. The external theme `alternate` object overrides complete routes. An omitted override inherits the primary layout. The shipped factory profile uses native layouts and an empty alternate object.

| Kind | Controls | Limits |
| --- | --- | --- |
| Grid | Launcher card columns, visible rows and gap | Integer gap 0–6 px, bounds by profile below |
| Row | Map toolbar, settings filter menu, shared status bar | Swap the two approved groups, gap 0–8 px |
| Column | Messages, contacts, team, tracks, network, agenda, settings, overlays, tools, paper and cellular screens | Swap two groups, gap 0–8 px |
| Editor | Compose editor and action row | Swap groups and independently reorder the two actions |
| Actions | Theme information and confirmation controls | Swap groups, select a row or column and reorder the two actions |
| Fixed | Shell navigation, stop tracking, USB confirmation and single-label toast | Native only |

A single member is written as `{"slot": "…"}`. An atomic group uses `{"group": ["…", "…"]}` in the exact declared order. Reorder the groups, never their members. A `fixed` array must match the registry exactly. The firmware retains ownership of visibility, text, permissions, navigation, confirmation, selection, data and event handlers. Missing or repeated groups, unknown slots, action bindings, absolute coordinates and unbounded nesting are rejected.

Slot groups correspond to the controls the device actually provides. The map keeps its canvas and moves its zoom and menu controls. The settings filter gap is horizontal padding at the menu edge. Pro moves the whole action bar while retaining the map viewport. On Watch, the conversation action group contains Reply and Back. Preset opens a list of phrases and the original phrase-selection handler sends a message. A layout cannot introduce a dedicated Send key or trigger a send from the Preset entry.

| Launcher target | Columns | Rows | Supplied Term List | Supplied Term Grid |
| --- | --- | --- | --- | --- |
| T-Deck | 1–4 | 2–4 | 2 × 4 | 3 × 3 |
| T-Watch S3 | 1–3 | 2–4 | 1 × 4 | 2 × 3 |
| Pager SX1262 / LR1121 | 1–6 | 2–4 | 2 × 4 | 4 × 3 |
| T-Deck Pro | 1–3 | 2–6 for one column, 2–4 otherwise | 1 × 6 | 2 × 4 |
| Tab5 / P4 TFT / P4 AMOLED | 1–6 | 2–6 | 2 × 6 | 5 × 4 |

## Wire contract and maintenance

The registry contains 86 route identifiers across all profiles. Of these, 82 support the operations above and four are fixed. A profile contains only its own subset. `theme_api=3.0` uses an 80-byte TMTB header with display identity, ten RGB tokens, entry count, stride, offset, length, the contract digest and a header CRC. Every 12-byte entry carries its route ID, mandatory slot count, a two-byte schema tag and two four-byte layouts. All-zero operands select the native arrangement. The signed release receipt covers the entire TMTB file.

The [reader](../../modules/ui_shared/include/ui/theme/layout_reader.h) validates the directory in order, checks each profile's permitted operands and packs the selected layout into one byte per route. The 87 bytes include an invalid-route sentinel. Zero selects native placement. Dashboard packs one of 210 grid combinations. Other routes store a gap, column selector and flow flags. Only the selected variant is resident. Layout lookup requires no per-frame file reads or dynamic page tree. The two variants share a single set of image assets. A failed card validation restores the verified factory directory or enters text recovery. Already created widgets are rebuilt through normal navigation or restart.

For a firmware contract change, append stable IDs, implement each new adapter and its tests, then run `python -B scripts/theme_layout.py --generate` to update the [generated include](../../modules/ui_shared/include/ui/theme/layout_routes.inc). Validate all nine profiles, negative fixtures, renderer and resource budgets. Changing a contract digest invalidates older packages for that contract.
