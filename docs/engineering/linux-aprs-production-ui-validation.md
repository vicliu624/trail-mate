# Linux APRS production UI validation

Status: engineering validation in progress on 2026-12-01. This record describes
production LVGL rendering on Cardputer Zero, not the earlier HTML design mockup.

## Build evidence

The complete `apps/linux_cardputer_zero` composition built successfully for
GNU/Linux ARM64 with Clang 19.0.1, using headers and libraries exported from the
device. The compiler explicitly targets `aarch64-linux-gnu`; it does not use an
Android runtime. A small C++ program was executed on the device to verify the
toolchain and GNU dynamic loader before the application build.

The full build completed all 1,374 steps, including Wayland, fbdev and native
capture executables. A subsequent ASM target correction and page changes also
built and linked successfully. These are unoptimized engineering binaries;
they do not establish release performance. The separate native GCC build later
completed successfully after correcting a missing board header in its source
snapshot and resuming after the device restart. Its final exit status was 0;
an incremental dry run reported no work remaining. Its AArch64 capture binary
also started on the device and rendered the APRS overview in a private root.

CPack generated the engineering `trailmate-cardputer-zero_1.2.4_arm64.deb`.
Package SHA-256:
`3c5bd84bf3ad330ef79cc5ba762ab5aab1658ec9b56b4e74f995657d3d977328`.
This is a local test artifact, not a published release.

After the contact overlay and keyboard-route fixes, CPack generated the
superseding engineering package
`trailmate-cardputer-zero_1.2.4+aprs.20261201.1_arm64.deb`, SHA-256
`2e46998f1400bb8281ed3d79b4079facfae3f8a8677e9cbae11cf8eabf9c1c58`.
The earlier artifact is historical and lacks those fixes. Neither package has
replaced the installed application yet.

The notification-recording fixes are included in the subsequent engineering
package `trailmate-cardputer-zero_1.2.4+aprs.20261201.2_arm64.deb`, SHA-256
`ea50d02f5fe604fc5e80f06eb1edee7cd8e06d5aadf38ff2815335c06463aaa4`.
This supersedes the earlier local artifacts; normal-entry deployment remains
an open acceptance item.

## Native rendering and input exercised

The real capture executable was uploaded and its hash checked. It runs on the
device with a private settings directory, private SD root and private cache.
It drives the production shell with keyboard events and renders at 320 by 170.
Existing installed application binaries and user data have not been replaced.

- Settings starts and opens its category menu.
- Keyboard navigation reaches the APRS overview and General settings page.
- Entering SSID 16 is rejected while the input remains available for correction.
- Entering BI8TCX saves the APRS callsign to the private test settings store.
- RF transmit remains disabled in these UI tests.

The first render exposed internal validation wording and a save notification
below the current viewport. The page now uses a human-readable SSID range,
fixed feedback above the scrolling list, and restores the edited field's focus.
The revised rejection modal has been rendered and visually checked. Native
keyboard replay also verified that saving BI8TCX shows `Saved` while keeping
Callsign focused, and cancelling the rejected SSID 16 draft returns to SSID 0
with SSID focused and the stale validation message cleared. Each capture process
exited with status 0; these observations are backed by inspected screenshots.

![Production APRS overview](../images/cardputerzero/aprs-production/aprs-home.png)

![APRS overview from the native GCC build](../images/cardputerzero/aprs-production/native-gcc-aprs-home.png)

![Saved callsign and retained focus](../images/cardputerzero/aprs-production/aprs-save-callsign-v2.png)

![Rejected SSID remains editable](../images/cardputerzero/aprs-production/aprs-invalid-ssid-v2.png)

![Cancelled draft and restored focus](../images/cardputerzero/aprs-production/aprs-cancel-invalid.png)

![Production APRS General page before entering a callsign](../images/cardputerzero/aprs-production/aprs-general.png)

## Contacts, Messages and Node info with private fixtures

`tests/ui_aprs_render_fixture` creates an explicitly labeled contact and message
through the production file store in an otherwise empty private capture root.
The symbol is synthetic person artwork for layout verification; it is not
claimed to have appeared in the measured RF status packet. The fixture creates
no position, disables RF TX and leaves the Bluetooth adapter disabled. Re-running
it against an occupied store was rejected with exit 2 and all record hashes
remained unchanged.

Observed native results with Reticulum selected as the current mesh protocol:

- The APRS favorite appears in the existing Contacts card, with APRS/RF source,
  a 24-by-24 person symbol, unknown position/distance and the native footer.
- Initial rendering exposed a default `Text` overlay label. The no-overlay
  branch now hides that label immediately; the first-frame rerender is clean.
- Messages displays the APRS source prefix, preview and unread count.
- Tab to select the row, then Enter for actions and Enter for Message opens the
  typed APRS conversation, showing the fixture body and APRS/RF provenance.
- Tab then I opens APRS Node info, showing BI8TCX-15 and unknown position.
- Reopening Messages after entering the conversation shows the unread indicator
  cleared, confirming the read-state writeback survived the process restart.

Keyboard inspection found that APRS shortcuts had been placed in the native
modal callback instead of the list callback, and lacked the mesh path's focused
row fallback. The APRS handling now resolves the focused row in the list
callback before routing a typed APRS key. Cardputer's existing F/Z/X/C direction
mapping remains intact: conversation acceptance uses the Enter actions path.
The capture tool also treats lowercase c as a map-center alias, so those earlier
attempts are not evidence of conversation navigation.

![APRS card, synthetic person symbol](../images/cardputerzero/aprs-production/contacts-aprs-fixture-v2.png)

![APRS source and unread indicator](../images/cardputerzero/aprs-production/messages-aprs-fixture.png)

![APRS conversation from actions](../images/cardputerzero/aprs-production/conversation-aprs-actions.png)

![APRS Node info](../images/cardputerzero/aprs-production/node-info-aprs-fixture-v2.png)

![Read-state after reopening Messages](../images/cardputerzero/aprs-production/messages-aprs-readback.png)

## APRS incoming-message notice

The Linux-only APRS renderer now presents a theme-colored modal with source,
callsign/SSID, message body and a Dismiss action. Duration zero remains until
dismissed; nonzero duration expires on the UI tick. Dismiss does not call any
read-state API. Multiple arrivals coalesce into a bounded latest-message notice.
Presentation waits behind existing overlays and higher-priority interruptions.
The renderer saves/restores the input group and its editing mode.

The production ARM64 capture executable ran these private-state cases on the
device with explicitly synthetic, RX-free UI data:

- `aprs-notice-fixed`: visible modal, text and contrast visually checked.
- `aprs-notice-dismiss`: Enter closes the notice and returns to Contacts.
- `aprs-notice-timeout-fixed`: one-second expiry passes its visibility check.
- `aprs-notice-focus`: one-second expiry also verifies restoration of the exact
  previous input group, focused object and editing mode.
- `aprs-notice-preempt`: two notices coalesce, a synthetic modal input group
  takes ownership, and the APRS renderer yields without clearing its overlay
  marker or changing its group. After that group closes, the notice resumes;
  the inspected screenshot retains `(2 new)`. This caught and fixed a count
  reset during suspension. Root deletion now clears the retained widget pointer.

![APRS incoming-message notice](../images/cardputerzero/aprs-production/aprs-message-notice.png)

This is native offscreen UI evidence. Real application interruption lifecycles,
external widget-tree destruction, end-to-end radio delivery to the modal and
physical LCD/keyboard acceptance still need verification. The initial
fixture had an overlong text and low-contrast caption; it was corrected before
the listed passing captures. The notice fixture is in the nonshipping capture
tool and does not enable radio transmission or alter the message journal.

## Private GIO position to native map

The owned-private-bus UI runner passed on Cardputer Zero. Its peer sends an
explicitly synthetic APRS position at 25.03883, 102.71833 after handshake and
forwarding enable. The production GIO backend, K10 adapter, APRS parser and
station read model feed the real Map page. No local GNSS position is injected,
no real controller is used, and the runner rejects any RF transmit command.

Case `native-map-1` produced an inspected 320x170 map render with the actual
24x24 person symbol and no callsign label. Case `native-map-open-1` dispatches
the rendered marker's click event and opens APRS Node info showing BI8TCX-15,
the person symbol and the exact decoded coordinate. This is not keyboard
selection or physical hit-testing. The private SD has no OSM tile, so the map
background reports Missing OSM; basemap layering remains unqualified.

![APRS symbol on the map](../images/cardputerzero/aprs-production/aprs-map-private-gio.png)

![Node info selected from the APRS map marker](../images/cardputerzero/aprs-production/aprs-map-node-info-private-gio.png)

## Received age on APRS Node info

The raw monotonic millisecond count has been replaced by a relative age such
as `Received 4s ago / APRS RF`. Source domain determines RF/Internet/Local;
unknown provenance is labeled unknown. Unqualified time or an observation in
the future yields `time unknown`. Unit checks cover second/minute/hour/day
boundaries, counter wrap and source labels. The ARM64 private GIO case
`native-map-age-2` passed and its inspected native screenshot shows the decoded
coordinate and a sensible four-second receive age. This age is calculated when
the page renders; continuous age-label refresh is not yet implemented.

![Relative receive age](../images/cardputerzero/aprs-production/aprs-map-node-info-age.png)

## Station report notice

`native-report-notice-2` runs the production GIO/core/runtime/UI path with a
private peer and position-report popup enabled. The peer delays its synthetic
position until the map is open; the nonshipping capture action requires a
normalized position and a visible notice. The inspected native image shows
APRS BI8TCX-15, Position report and Dismiss. Reports do not carry unread-message
semantics. No actual controller or RF transmitter is used.

![APRS position-report notice](../images/cardputerzero/aprs-production/aprs-report-notice.png)

The earlier `native-report-notice-1` image captured the menu after a startup
navigation interruption and is rejected as presentation evidence.

## Map marker keyboard focus

The first keyboard attempt reached a marker after ten Tab events but Enter
returned to the menu. Its process exit was insufficient acceptance. A stricter
case reproduced `APRS marker focus lost during refresh` after a 600 ms wait.
The layer had hidden all markers before showing current slots on each refresh;
LVGL consequently moved focus away from the temporarily hidden control.

The renderer now leaves current slots visible and hides only unused slots
after projection. A read-model error still hides invalid markers. The
`native-map-keyboard-focus-after` private-GIO case passes: normal Tab events
reach the marker, its focus survives three refresh periods, and Enter opens
the visible APRS Node info for BI8TCX-15. Page-title/callsign/overlay assertions
and the inspected screenshot confirm the result. The initial menu screenshot
is rejected. LoRa is disabled for this test; no real BLE controller is used.

![Node info opened through keyboard events](../images/cardputerzero/aprs-production/aprs-map-keyboard-node-info.png)

This UI fix is installed in dev5. Physical key scanning and APPLaunch
handoff remain separate, as do moving-station ordering/retirement edge cases.

## APRS overlay teardown

The nonshipping capture tool can request normal teardown with
`TRAIL_MATE_CAPTURE_RELEASE_CHECK=1`; the private-bus runner exposes this as
`--release-ui`. It observes deletion of the visible APRS overlay, calls the
production `ShellSession::releaseUiBindings()` and then returns normally so
the host and display destructors run.

`node-info-release-before` reproduced an APRS Node info overlay surviving that
release point. The release function now unbinds APRS presenters and closes the
notice and APRS pages after releasing text input, before exiting the underlying
app or destroying LVGL. Both ARM64 private-bus cases `node-info-release-after`
and `report-release-after` exit successfully and log
`APRS overlay released before display destruction`. The latter exercises a
visible position-report popup. No real Bluetooth controller or RF TX is used.
This fix is included in the installed dev6 package.

## Stable map entity slots

The map layer now reserves surviving entities' button slots before assigning
new arrivals. Identity includes the APRS callsign/SSID, entity kind and entity
name; coordinate, symbol and observation-time changes do not replace identity.
An unused slot is hidden, and a reused button is hidden before rebinding so
focus cannot silently follow a replacement entity during an update.

`tests/aprs_map_marker_slots` passes reorder, removal, newcomer-before-survivor,
coordinate/symbol/time update, SSID and object/item/name distinction cases.
The APRS UI compile target and full ARM64 application build pass. The native
private-GIO `stable-slots-keyboard` case also passes keyboard selection, opening
Node info and normal overlay teardown with no RF TX. That native case contains
one remote position. A separate `tests/aprs_map_native` target compiles the
production map layer against real LVGL with a controlled read model and a
recording Node info entrypoint. It passes three-entity reorder, preceding-entity
removal, coordinate update and newcomer cases while asserting the same button
pointer, keyboard focus and clicked entity. It also checks that a pressed button
is not rebound before its click and that retirement hides it after release.
The initial test attempt queried markers before layout had run; adding a layout
pass to the test driver corrected the fixture and required no production change.
This target does not exercise the full Node info modal, physical keyboard,
BlueZ or radio. This change is included in the installed dev7 package.

## Native symbol browser

The original five-button browser footer was rejected during user review. The
current browser retains only Back and Menu; pagination, table switching and
assigned-only filtering use the shared bottom-bar popup menu. The menu transfers
keyboard focus to enabled items and restores page controls when closed, and is
reset before redraw or page destruction. Native cases
`symbols-menu-browser-2`, `symbols-menu-next-2`, `symbols-menu-alternate-2` and
`symbols-menu-menu-2` all exit 0. The last case opens the popup with the M key.
Inspected replacement screenshots show the two-button footer and the popup;
the previous crowded-footer images are no longer acceptance evidence. This
product change is included in installed dev7.

`symbols-menu-keys-1` also passes using the shell's input queue: M opens the
menu, Backspace closes it and restores focus to Menu, then M, Down and Enter
select Switch symbol table and render the alternate table. This covers native
key-event routing, not the physical keyboard scanner.

![Symbol browser menu](../images/cardputerzero/aprs-production/aprs-symbols-menu.png)

Symbol persistence also passed through the production UI: `aprs-symbol-save`
selected Police and Save & use, waited for revision advancement, and verified
slot 0 as `/!` and selected slot 0. A separate process running
`aprs-symbol-verify` against the same private store loaded revision 1 and the
same settings. Both processes verify APRS disabled and RF TX permission off.
Logs are `symbols-save-1.log` and `symbols-restart-verify-1.log` in the device
integration directory. This proves process-restart persistence, not power-cut
or physical keyboard acceptance.

The nonshipping capture actions `aprs-symbol-browser`, `aprs-symbol-next` and
`aprs-symbol-alternate` open production APRS settings and follow the General,
Symbol presets and Person buttons. They run with separate private settings,
SD and cache roots. Native ARM64 cases `symbols-primary-2`, `symbols-next-1`
and `symbols-alternate-1` exit successfully. Inspected 320x170 images show the
primary table, different entries after Next, and the alternate table after
Table. Dedicated 24x24 art, disabled unassigned entries, selection and footer
controls are visible in the existing theme.

The initial `symbols-primary-1` case is rejected: the test expected the settings
page title instead of the browser's `Symbols / Primary` title. Correcting that
assertion required no product change. These cases verify browsing and table
switching, not symbol selection/save persistence or physical key scanning.

![Primary symbols](../images/cardputerzero/aprs-production/aprs-symbols-primary.png)

![Next primary symbol page](../images/cardputerzero/aprs-production/aprs-symbols-next.png)

![Alternate symbols](../images/cardputerzero/aprs-production/aprs-symbols-alternate.png)

## Native alternate symbol overlay and cancellation

On 2026-12-02, four additional native ARM64 cases passed on Cardputer Zero:
`aprs-symbol-overlay-preview`, `aprs-symbol-overlay-cancel`,
`aprs-symbol-overlay-save`, and `aprs-symbol-overlay-verify`. These use the
production LVGL settings page and separate private settings/SD/cache roots.
APRS and RF TX remain disabled throughout. The capture tool is not packaged.

The preview case focuses the alternate-symbol text field and submits `A`
through the shell input queue. The cancel case returns to Symbols / Alternate
and checks unchanged settings revision, symbol slots and active slot. Save &
use commits slot 0 as `A#`; a separate process reloads that exact value. All
four cases exit 0; [the receipt](aprs-symbol-overlay-evidence.json) records the
capture executable and image/log hashes. This qualifies native key routing,
not physical keyboard scanning.

The inspected 320x170 edit image has a readable overlay field and Save & use
control, with only Back and Menu in the footer. No controls overlap. The save
image catches the transient Saving state and is not evidence of the final
Saved notice; commit/reload assertions establish persistence separately.

![Alternate symbol overlay editor](../images/cardputerzero/aprs-production/aprs-symbol-overlay-edit.png)

## Remaining physical and integration acceptance

Normal package installation and launcher execution, physical keyboard/LCD
verification, Contacts/messages across the remaining mesh protocols, Map marker
interaction, symbol browser, scan/reconnect/error flows and full settings-page
interaction coverage remain open. Direct Cardputer Zero Bluetooth acceptance
remains open. Independent RF TX reception has passed with the Windows
diagnostic control and PlutoSDR; see the hardware validation evidence. That
result does not qualify the native Linux Bluetooth connection.
