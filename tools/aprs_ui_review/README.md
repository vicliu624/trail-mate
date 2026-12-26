# Cardputer Zero APRS visual review

Throwaway native LVGL rendering harness. Not included by any production build.
This preview does not resume radio/APRS runtime implementation beyond the user's
interface review checkpoint. Cardputer Zero is the Linux 320 x 170 target.

The harness imports the existing `two_pane_styles.h` palette and the Linux LVGL
font configuration. It follows the compact header/list/footer geometry and
keyboard-first controls. Contacts directly instantiates the current production
`contacts_node_card_view.h` component; it does not approximate Contacts as a
dense peer list. Other widgets are illustrative layouts, not production action
wiring. All populated content is fixture data.

Screens: Extensions, radio disabled, radio receiving, APRS settings, mixed-source
Messages, APRS conversation, mixed-source Contacts, station Map and diagnostics.
The map is a schematic sample, not actual map tiles or a local GNSS observation.
The sample connected firmware, packet count and loss count are not acceptance
evidence. APRS Settings now has 31 reachable APRS pages (33 including the sampled
existing Profile/category menu), with all ten saved positions, all three smart
profiles, all five statuses and both eight-hop paths. The coverage table records
each field. Schema versions and selected-peer address internals are not separate
user settings. Existing Trail Mate categories remain unchanged.

The browser interaction overlay supports card navigation, source filtering,
search, Info/actions, category menus, scroll-to-field, nested settings, text and
choice editors, named category checkboxes, Save/Cancel and in-memory focus
restoration. Existing non-APRS categories are read-only context. It uses browser
controls over LVGL captures, not a native LVGL input adapter. No change persists.

Build and render from the repository root:

```sh
cmake -S tools/aprs_ui_review -B .codex-build/aprs-ui-review
python tools/aprs_ui_review/import_symbol_art.py
cmake --build .codex-build/aprs-ui-review --config Release --target aprs_ui_review
python tools/aprs_ui_review/catalog.py
.codex-build/aprs-ui-review/Release/aprs_ui_review.exe docs/images/cardputerzero/aprs-review
python tools/aprs_ui_review/gallery.py
node tools/aprs_ui_review/test_interaction.cjs
python tools/aprs_ui_review/check_coverage.py
```

The final gallery step needs Pillow. On single-configuration Linux generators,
the executable is directly under the build directory rather than `Release/`.
No BlueZ, hardware, networking, storage or existing app setting is accessed.

Review artifacts: [gallery](../../docs/images/cardputerzero/aprs-review/index.html)
and [overview](../../docs/images/cardputerzero/aprs-review/overview.png).
Also see the [interactive review](../../docs/images/cardputerzero/aprs-review/interaction.html),
[settings overview](../../docs/images/cardputerzero/aprs-review/settings-overview.png)
and [field coverage](../../docs/images/cardputerzero/aprs-review/settings-coverage.md).
The Node checks cover the interaction model, not native evdev or browser DOM
events. Local browser navigation was blocked by the tool's file-URL policy;
no browser end-to-end validation is claimed. Native captures were inspected.
The interface checkpoint remains paused; do not treat these fixtures as service
or hardware verification.

## Symbol-art review

`import_symbol_art.py` reads the sibling aprs-weave project's original A8 arrays
and metadata, with no resampling or redrawing. It generates an ignored C++17
header under the review build directory, records source SHA256 hashes, and emits
24x24 alpha icons for the browser overlay. No production dependency is added.
The native renderer uses persistent LVGL A8 descriptors and the existing palette;
overlay badges occupy the lower-right corner. All 94 slots of each table are
captured (24 four-row pages per table), including explicitly unassigned slots.

The [symbol review gallery](../../docs/images/cardputerzero/aprs-review/symbols.html)
includes Person, Bicycle, Car, YY and A> contact cards, the visual preset selector,
both complete symbol tables, and the overlay confirmation page. Map shows only
24px symbols on 30px backing plates with a selection border. Callsigns, source
and last-heard information appear on Node info, not as persistent Map labels.
Map Info returns to the map; the native map is a schematic fixture, not tile or
GNSS acceptance. Screens are 320x170; overview images use nearest-neighbor 2x
display so native pixel shape remains visible.
