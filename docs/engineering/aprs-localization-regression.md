# APRS localization regression

Status: incomplete. No new locale pack release or device deployment is qualified
by this document.

## Runtime routing

APRS pages use the existing extension-backed `ui::i18n` runtime. Static labels
and options use translation lookup; received message text, callsigns, coordinates
and saved user content use the content font route. Formatted UI text uses the
shared format and UI font route. No page-local translation dictionary or
additional font loader is introduced.

Received summaries now translate the full sentence format and its age/source
components. Clock qualification, future-sample rejection and unsigned counter
wrap behavior are retained. The formatter is supplied by the UI; host tests can
exercise the calculation without linking LVGL. Production supplies the existing
`tr()` and `format()` services. Age refresh is gated by elapsed seconds and locale
changes, including when age display is disabled.

Node-info paths use a translated format with raw path data. Static page titles
use translation lookup, while station and conversation titles retain their
content. Editor errors use the shared text/font setter. Invalid-setting messages
use a complete format key instead of concatenating an English prefix. Notification
titles and dismissal captions use shared translation/formatting; message bodies
retain their original content.

## Source audit

`tools/validate_locale_packs.py` now also checks
`modules/ui_aprs_runtime/{src,include}`. Its scoped factory argument definitions
recognize APRS `label(parent, key)`, `button(parent, key, ...)`, and the injected
summary formatter. These definitions do not classify content setters as
translation calls or change the interpretation of unrelated C++ formatters.

The audit reads page titles, field labels and newline-separated choice options
from the actual generated `modules/core_aprs/src/settings_catalog.inc`. Internal
page IDs, field keys and target IDs are excluded.

On December 2, 2026 the expanded validator initially reported 308 missing-key occurrences,
including three existing Reticulum UI findings. Occurrences include repeated
keys. This is a failing coverage gate, not a successful localization result.
Ternary/dynamic labels, symbol names and remaining raw text sites still require
manual inventory and additional extraction coverage.

The Simplified Chinese source bundle now adds 207 distinct translation keys,
bringing its table to 1,150 keys, and advances its source package version from
1.4.2 to 1.4.3. The currently implemented source-coverage check reports no missing
Simplified Chinese keys. This is not proof that every runtime-selected string
has been inventoried. At that checkpoint the other twelve locale tables lacked
these keys, producing 2,484 missing-key occurrences. The unchanged protocol
identifiers APRS, APRS-IS and Mic-E are explicitly
allowed as standard names, following the existing SSID/GNSS rule; translated
prose is not exempted. Printf placeholder extraction now includes dynamic width
and precision such as `%.*s` and `%*.*f`.

Font range checks found eleven missing Chinese characters before regeneration.
All four Simplified Chinese font recipes were rebuilt, including the extension
fonts whose charsets exclude the primary font. Generated source charsets and
ranges are synchronized. The current 611 distinct non-ASCII translation
characters are covered by both primary ranges. Real LVGL binary-loader tests
verify every generated charset: 3,205 glyph mappings per primary font and 3,589
per extension font. This x64 MSVC test does not measure the required 32-bit GNU
loader allocation payload. RAM estimates remain unqualified for the regenerated
artifacts pending that test. No memory-profile limits were increased.

See `aprs-zh-localization-evidence.json` for source counts, font artifact hashes,
glyph checks and explicit outstanding gates. The staged font generation is not
a published archive/catalog update or a device package installation.

Spanish and French now each add the same 207 keys and reach the 1,150-key
canonical set without duplicates, malformed rows or placeholder mismatches.
Their existing `review` status is retained. The European Latin source bundle
version advances from 1.3.2 to 1.3.3. Ten remaining locale tables still each lack
207 keys, so the full structural gate remains failing with 2,070 missing-key
occurrences and no other structural errors at this checkpoint.

The complete French range audit exposed U+00C2 and an existing U+00A0 omission.
The charset generator previously discarded all Unicode whitespace. It now
preserves the two nonbreaking spacing glyphs U+00A0 and U+202F in locale text,
seed files and exclusions; ASCII spaces and file separators remain omitted.
The new regression has two failures before the fix and three passing cases
afterward. The existing three font-recipe tests and eleven source-audit tests
also pass. The rebuilt Latin font passes all 60 glyph mappings with the real
LVGL loader, including the required nonbreaking space. Both Spanish and French
now have no missing advertised glyphs. This remains an x64 glyph check, not a
32-bit RAM-budget measurement.

German, Italian, Dutch, Polish and Portuguese (Portugal) subsequently each add
the same 207 keys. All seven European Latin locale tables now have 1,150 keys,
zero missing/extra/duplicate keys and no placeholder mismatches. Their `review`
status remains unchanged, and the still-unpublished bundle version remains
1.3.3. The Italian additions exposed U+00C8; after rebuilding and synchronizing
the shared font, all seven complete locale texts have no missing advertised
glyphs. The real LVGL binary loader verifies all 61 generated glyph mappings.
The font binary is 2,520 bytes; this file size is not its retained RAM budget.
See the updated `aprs-eu-localization-evidence.json` for the artifact hash and
per-locale results. At that checkpoint Arabic, Russian, Japanese, Korean and
Traditional Chinese each lacked 207 keys, leaving 1,035 missing-key occurrences.

All five remaining locale tables now add those 207 keys. All thirteen external
locales have the same 1,150-key set, with zero missing, extra, duplicate,
malformed or placeholder-mismatched entries. `validate_locale_packs.py`, the
eleven source-audit tests, the Agenda locale/range checks and site i18n tests
all pass. This establishes the currently inventoried key set, not coverage of
every runtime-selected symbol name or dynamic message.

The Traditional Chinese (Taiwan), Japanese and Korean source bundles advance
to 1.3.3; the Cyrillic bundle advances to 1.4.3 and Arabic to 1.3.3. Existing
review/release classifications remain unchanged. The regenerated CJK binaries
pass complete charset glyph lookup: 630 mappings for Traditional Chinese,
535 for Japanese and 464 for Korean. Russian passes all 74 generated glyph
mappings, including the previously omitted nonbreaking space. Arabic passes
all 46 distinct non-ASCII characters used in its current translations; its
historical broad seed, contextual shaping and RTL layout remain unqualified.
Traditional Chinese retains the existing font recipe, so Taiwan regional glyph
form quality is not established by the glyph-presence test.

Generated charsets and ranges are synchronized for these bundles. All currently
inventoried translation characters are inside the declared UI font ranges.
Font RAM metadata, runtime language switching, remaining dynamic-source
inventory and native layout still need verification. No memory-profile limits
were increased, archives published, or installed device packages updated.
`aprs-all-locale-structure-evidence.json` records the full table/range results,
five rebuilt font artifacts and explicit outstanding gates.

The audit is now stricter than that structural checkpoint: it also reads
static/conditional assignments to APRS notice, title and delivery-state fields,
plus the actual vendor symbol-name table. Comments, sample strings and titles
concatenating user/station data are excluded. A new unit case covers conditional
assignments and semicolons inside literals. Twelve source-audit tests pass.
The expanded gate reports 168 missing occurrences representing 167 distinct
keys, so the current overall localization validation is failing again. The
thirteen existing 1,150-key tables still match each other; equality alone did
not establish complete runtime-text coverage. See
`aprs-dynamic-source-audit-evidence.json` for the outstanding keys.

A GNU ARM32 LVGL font-memory probe is being prepared independently of the
production application. It reuses the existing allocation wrappers and
destroy-time release assertions; there is no new firmware allocator. Tool
installation required a per-command direct APT connection because the device's
configured loopback proxy was offline. Global proxy settings were not changed.
The ARM32 compatibility executable ran on the ARM64 kernel. The subsequent
measurement and metadata correction are recorded below.

The expanded metadata scan also reads literal overlay/iGate descriptions from
the symbol decoder and report categories from the service contract. Thirteen
source-audit tests pass. Simplified Chinese now adds all 180 distinct dynamic
keys (167 initially found, plus overlays and report categories) and reaches
1,330 keys. Its broader source-coverage check and advertised glyph checks pass.
At that checkpoint the other twelve tables had 1,150 keys and each lacked these
180 additions, producing 2,160 missing occurrences. Structural
equality at the earlier 1,150-key checkpoint is not the current acceptance state.

The latest Simplified Chinese fonts were regenerated and tested with the actual
GNU ARM32 LVGL loader. All ten staged fonts pass their glyph checks and the
allocation-wrapper assertions that destruction releases all probed allocations.
Seven manifests underestimated retained payload plus the existing allowance;
they are corrected without increasing any memory-profile cache limits:

| Font | Retained payload | Corrected estimate |
| --- | ---: | ---: |
| ja-cjk | 44,083 B | 46,080 B |
| ko-cjk | 28,507 B | 29,696 B |
| tdeckpro-zh-hans-core | 139,072 B | 140,288 B |
| tdeckpro-zh-hans-ext | 153,116 B | 154,624 B |
| zh-hans-core | 225,825 B | 227,328 B |
| zh-hans-ext | 251,517 B | 252,928 B |
| zh-hant-cjk | 51,745 B | 53,248 B |

Estimates follow the existing rule: round retained payload upward to 1 KiB and
add a further 1 KiB. Final ARM32 remeasurement against the updated source
manifests reports sufficient estimates for all ten fonts. The receipt includes
artifact hashes, allocation counts and loader peaks in
`aprs-font32-memory-evidence.json`. This measures LVGL allocation requests,
excluding allocator headers/alignment, libc I/O, total application heap and
actual ESP allocator behavior. Arabic uses all current translation characters;
its broad seed and shaping remain separately unqualified.

Symbol terminology is checked against the official APRS
[base symbol specification](https://www.aprs.org/symbols/symbolsX.txt) and
[map icon guide](https://www.aprs.org/iss-aprs/issicons.html). In particular,
ATV denotes amateur television; the value-sign symbol denotes a numeric
signpost rather than a monetary value.

The seven European Latin locale tables subsequently add all 180 dynamic keys
and now each contain the same 1,330 keys as Simplified Chinese. No duplicates,
extra keys, empty values or placeholder mismatches are reported. Their existing
`review` status and the unpublished bundle version 1.3.3 are retained. The full
translation texts use 61 distinct non-ASCII characters, all already present in
the shared Latin font; no font regeneration or cache-budget increase is needed.
The GNU ARM32 loader verifies those 61 characters with retained allocation
payload 2,692 B, peak 2,714 B and successful destroy-time release assertions.
The existing 4,096 B estimate remains sufficient under the project allowance.
See `aprs-dynamic-latin-evidence.json` for per-locale results and artifact hashes.
At that checkpoint Arabic, Russian, Japanese, Korean and Traditional Chinese
still lacked 180 keys each, leaving 900 missing-key occurrences.

Those five tables now also include all 180 dynamic keys. All thirteen external
locale tables contain the same 1,330 keys. Full table/manifest/source validation,
the thirteen source-audit tests, Agenda locale/range coverage and site i18n tests
pass. Review classifications remain unchanged. `aprs-all-dynamic-locale-evidence.json`
records this current checkpoint and the still-unqualified runtime/quality gates.

Traditional Chinese, Japanese and Korean fonts were regenerated for the full
translation text and pass all 755, 629 and 501 generated glyph mappings,
respectively. Their new GNU ARM32 retained payloads and corrected estimates are
shown in the table above. A final ten-font probe against updated manifests
passes all metadata allowances and destroy-time release assertions. Russian's
existing full generated charset remains covered. Arabic's current text still
uses the same 46 distinct non-ASCII glyphs, checked in the probe; its broader
advertised seed, contextual forms and RTL layout are not qualified by that test.
No memory-profile limits were increased. The language-table allocation audit
is recorded separately from font payload measurements below.

## Translation table allocation audit

The shared parser now counts usable rows before reserving its final translation
vector, and decodes string views without temporary substring copies. It retains
the prior skip/decode/sort behavior. File read failures and row-count changes
between passes release the incomplete table. Catalog registration validates and
counts through the existing streaming reader without constructing a table;
activation owns the complete table. Existing inactive-table release is retained.

A GNU ARM32 probe uses the actual LVGL line reader, a captured legacy parser and
the production helper for all thirteen current tables plus the original 943-key
Chinese table. Counts and content checksums match in every case. Current Chinese
retained allocation payload is 93,293 B, versus 127,757 B with geometric growth;
peak is 93,534 B versus 171,979 B. The original smaller table used 71,747 B, so
added translations still cost 21,546 B after optimization. Catalog-only checking
retains no table and peaks at 362 B of probed C++ allocation requests for these
inputs. Allocator headers, C/libc/LVGL allocations, IO buffers and stack are not
included. `locale-table-memory-evidence.json` records all source and data results.

Functional parsing tests, ARM64 application builds, the ESP Pager build and the
native English/Chinese page roundtrip pass with this loader. Native logs show
Chinese loading, release on return to English and reloading on reactivation.
APRS remains excluded from ESP. This is not an actual ESP whole-heap or task-stack
qualification, and missing-font rollback/other runtime pages remain outstanding.

## Verified checks

- Thirteen source-audit unit cases pass, including scoped factory extraction,
  non-translation content exclusion, generated catalog UI columns, comments,
  quoted sample code, raw strings and placeholder retention.
- Received-summary tests pass for English behavior and injected translation of
  the complete sentence, numeric age format, unknown time and hidden age.
- ARM64 Wayland, fbdev and screenshot tool builds complete successfully.
- ESP stack hygiene guard passes; APRS remains Linux-only.
- Seven native Cardputer Zero cases pass with private radio/TX-disabled
  fixtures: four node-info age/path combinations (including keyboard scrolling
  and focus behavior), notification display, timeout and preemption. See
  `aprs-localization-native-regression-evidence.json`. Capture SHA-256 is
  `7942790587014c8c7beb8e7dad76b537ea6f832bfe30059c3b1b0df51c1c392c`.

External pack lookup, all supported languages, runtime switching, glyph coverage,
layout and font-budget behavior still need qualification. English native capture
regressions alone cannot prove these requirements.

## Native English/Simplified Chinese roundtrip

The production Cardputer Zero page path now passes `en -> zh-Hans -> en ->
zh-Hans` using an isolated locale-table override and the existing read-only Linux
FreeType packs. Each iteration opens Radio, Diagnostics, General/identity and
Conversation. Assertions check the active Chinese glyph, translated titles and
controls, unchanged BI8TCX identity and raw fixture message text, unchanged APRS
settings revision, restoration of the caller's input group/focus and deletion
of all temporary APRS page objects. Eight screenshots cover both languages.

Visual inspection exposed an untranslated `Select device >` value that direct
literal/catalog scans did not cover. The unselected-peer value now formats the
existing translated `Not configured` label with its navigation arrow; selected
MAC addresses retain their Content font route. The clock-policy value uses the
existing translated `Auto` key, and generic navigation values use only an arrow.
Setting value columns now grow into remaining flex space instead of taking a
second fixed percentage; symbol rows retain their explicit icon/value widths.
The scrollable content reserves the current scrollbar style's width on its
right edge, so aligned values are not placed beneath that overlay.
Bounds/non-overlap assertions pass in both languages for Radio and identity
rows. The original fixed-column baseline also passed those geometric checks;
the confirmed regression was the untranslated value, not a proven out-of-bounds
row. Native verification now explicitly requires the translated prompt.

`aprs-native-locale-roundtrip-evidence.json` records the final executable,
translation table and image hashes. Screenshots under
`docs/images/cardputerzero/aprs-production/aprs-*-zh.png` show the actual native
render. This does not qualify physical keyboard/LCD operation, missing-font
fallback, every page, other review languages or the radio link. Radio and RF TX
were disabled and installed application data/packages were not changed.

## Contacts card regression

The APRS card now translates its provenance badge, unknown distance/position,
distance format and receive-age summary through the existing runtime. Coordinates
and display names retain the Content font route. Epoch-based contact age shares
the existing translated age units and complete receive sentence with Node info,
without treating persisted UTC timestamps as a wrapping monotonic counter.
Unit tests cover 90-day history, future/unknown times and integer overflow, and
retain the existing monotonic-wrap cases. No new locale keys are required.

Eight native English/Chinese age/distance combinations pass, followed by four
age-enabled cases whose wait spans the complete Contacts refresh period. Tests
require the fixture display name unchanged, display policy respected, age label
updated without deletion and keyboard focus preserved. The card remains a card
with its original 24px icon. `aprs-contact-locale-evidence.json` records both
executables and their cases; `aprs-contacts-en.png` and `aprs-contacts-zh.png` in
the production screenshot directory show the actual renders. Valid remote
coordinates, local GNSS distance and other review languages remain unqualified
by this fixture. Source inspection confirms map markers still omit persistent
callsign labels; map marker unit regression also passes.

## Native missing-resource fallback

The native capture test uses marked private synthetic locale/font fixtures; it
does not promote any real review locale or change installed resources. It checks
unknown locale IDs, a locale pruned for a missing font dependency, removal of a
registered but uncached UI font file, and removal of a registered translation
file. Unknown/pruned IDs leave Chinese active. Resource activation failures
follow the existing contract: release translation storage and fall back to
built-in English, avoiding a two-table peak. The APRS Radio page opens in the
resulting language, and reactivating valid Chinese succeeds after each failure.
The lost-font test's three-entry table is explicitly released in the native log.

The initial test font used `usage=both` and was preloaded by the existing Linux
small-content-supplement policy, so removing its backing file did not force a
load failure. That run was not accepted as failure-path coverage. The final
fixture uses `usage=ui` with a built-in content font, preserving the cache policy
while keeping the faulted font unloaded until activation. The final test verifies
no preload occurred, temporarily renamed assets were restored, and no
`.withheld` file remains. `locale-resource-fallback-evidence.json` records the
executable, log and restored-asset hashes. This qualifies the tested Linux native
resource-loss paths, not allocator exhaustion, corrupt fonts, Arabic shaping,
physical input/LCD or radio interoperability.
