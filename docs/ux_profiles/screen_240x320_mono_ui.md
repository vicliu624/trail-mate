# 240x320 Monochrome Screen Contract

## Scope

This document defines the reusable text-first projection for portrait,
monochrome `240x320` displays. It is selected by an app catalogue through the
existing `AppScreen` lifecycle and is not tied to T-Deck Pro, a modem model,
an EPD controller, or a particular input board.

The [T-Deck Pro host](tdeck_pro_text_ui.md) supplies a paged icon launcher,
bitmap font and display driver. Other `240x320` monochrome targets can select
the same pages by providing a host and the capability ports described below.

## Screen ownership

| Layer | Owns | Must not own |
| --- | --- | --- |
| Catalogue / `AppScreen` | stable app identity and active-screen lifecycle | 240x320 page geometry or device service implementation |
| `screen_240x320/screen_app.cpp` | LVGL root, common text widgets, focus and page dispatch | capability-specific rendering, state or commands |
| `bottom_controls.h` and `action_menu.h` | soft-key layout, menu items, shortcuts and temporary input focus | domain state or contact, radio and call actions |
| One `*_page.cpp` per page | its text projection, initial actions and page-local transient state | board/display/modem/radio/storage implementation |
| Generic page port | compact capability snapshot and typed user intent | target-specific drivers, AT commands, power rails or refresh policy |
| ESP/runtime adapter | projection from existing runtime services into generic ports | LVGL widgets, menu focus or page layout |
| Board/display host | panel transfer, refresh policy, fonts, keyboard/touch mapping | page state or domain actions |

`screen_240x320` contains no board macro, board header, modem model, EPD
refresh request, display-driver call, or hardware random source. Missing
capability ports are valid and render an explicit unavailable state.

## Geometry and input

The standard application layout uses physical pixels on a portrait
`240x320` display. Dedicated views such as Map and the cellular editors
provide their own body geometry.

- The generic page header is 28 pixels high with white text on a black
  background. Cellular pages use a separate black title tab and a status
  label. Tap a menu-enabled title to open its commands.
- The body begins at `y=36` with 8-pixel side margins and up to ten rows
  spaced 20 pixels apart.
- The feedback line above the bottom bar holds action results. The bar at
  `y=260` is 60 pixels high. Back or Cancel sits on the left, the main
  action uses a black center button and the menu icon and label sit on the
  right. The focus underline is independent of the center button's fill.
  Confirmation pages may omit Menu. The call overlay uses call-specific
  controls in this area.
- Lists use inverse-video selection. Keep the selected item in view when
  crossing a page boundary. A tap selects and opens a row. A two-line chat
  row has a single selection and action for its name and preview.
- In navigation mode, **W/S** moves focus or browses list entries. **Enter**
  activates the focused control or opens the selected entry.
  **Backspace** returns to the parent route or requests exit through
  `ui_request_exit_to_menu`. An editor consumes its own text and deletion
  keys. The host owns launcher shortcuts.
- Pages render on entry, user actions and changes in displayed state.
  Static pages do not own an idle redraw timer or request a full waveform.

### Action menus

`ActionMenu` adapts the shared [bottom-bar menu](../uiux/components/bottom_bar.md).
The shared component positions the panel above its anchor, handles scrolling,
and dismisses it on an outside tap or Back. The adapter supplies 32-pixel
monochrome rows and a temporary keyboard group. Opening the menu preserves
the page's focus. Closing restores that group and its editing state only
while the menu still owns input. A newer call overlay retains priority.

Tap **Menu**, tap a menu-enabled title, or press **M** or **$** outside text
editing. Use **W/S** and **Enter** or the letter shown alongside an action.
**M**, **$**, **Backspace**, **Esc** and the left arrow dismiss an open menu.
The launcher reserves **M** for Messages while the launcher grid has focus.
Confirmation actions still require explicit selection. Reset an action menu
before rebuilding its route or deleting its LVGL root.

### Application settings

On T-Deck Pro, **Menu → Settings** or **G** opens the options associated
with the current application. The calling page stays mounted with its
selection, draft and keyboard focus. Back moves from the editor to the
option, then to the option list and finally to the calling page. The full
Settings application retains its own entry point and maintenance workflow.

| Starting application | Source of settings |
| --- | --- |
| Map | Map layer, coordinates, contours and track preferences |
| Sky | GPS receiver and position options |
| Tracks | Track recording, interval and format from Map |
| Mesh chat | Chat defaults and channel options |
| Team | Squad acknowledgements and channel options |
| Contacts | The device's own node name and short name |
| Network | Network options and saved Wi-Fi connections |
| Walkie | Device speaker volume |
| Add-ons | Wi-Fi options for catalogue access |
| Scanner | Radio parameters for the active protocol |
| Phone, Recents, Blocked or Voice messages | Call settings with Voicemail, Audio gain and Blocked numbers |
| Messages, Message or New message | SMS settings with the message center |
| Mail | SMTP account settings |
| Wireless | Mobile APN, username, password, data and time controls |

The non-cellular routes filter the existing `RuntimeSettingsSource`
snapshot and use its action sink or the Wi-Fi runtime. Credentials open
in an empty masked editor. Keep rejected edits available for correction.
Closing a nested page releases the temporary controls. Exiting an app
from inside its settings must also release the retained parent view.

## Page coverage

Each catalogue entry retains its original application identity.

- **Map** keeps a dedicated `240x240` shared-tile viewport at physical origin
  `(0,0)`, a status line at `y=242` and a bottom bar. The map uses the existing tile
  runtime and draws the current-position overlay only when the workspace
  snapshot has a valid fix. Center, Zoom and Base Layer actions update the
  existing `MapWorkspace` intent boundary. Dragging commits the new center
  only when the gesture ends. **C** centers the view, **+** and **-** change
  zoom, and **L** cycles the base layer.
- **Sky Plot** retains its polar chart, receiver state, satellites and GPS
  toggle. **Network** shows mesh and Wi-Fi status, radio settings and activity.
- **Settings** keeps the shared Profile, Mesh, Radio, Wi-Fi, Location,
  Device and Maintenance workflow. A dedicated editor handles text and
  secrets. Firmware update, erase and reset operations keep their existing
  confirmation steps.
- **Tracker, Walkie, SSTV and USB Storage** read `RuntimeFeaturePort` snapshots
  and send Start, Stop and monitor intents. The ESP adapter delegates to existing services.
- **Chat** uses **Conversation List → Conversation → Compose**. Compose is an
  independent LVGL page with a focussed multi-line input, preserved draft on
  Cancel, and an explicit Send return to the conversation. Contacts
  enter this route through a typed conversation id rather than constructing a
  composer themselves.
- **Team** supports **Status → Members → Member Detail**, **Status → Team Chat →
  Compose**, and **Status → Leave Confirmation**. Team chat owns a different
  snapshot, selection and draft from ordinary Chat. Neither flow is allowed to
  alter the other's state.
- **Contacts** uses **Contact List → Contact Detail → Chat Conversation**. The
  detail page is the boundary that validates the selected peer and protocol
  before routing to Chat.
- **Extensions** uses **Package List → Package Detail → Install/Remove Confirmation**.
- **Protocol Probe** uses **Overview → Candidate Detail → Apply Confirmation**.
  The `ProtocolProbePort` owns the radio scan worker.

### Cellular routes

Four independent catalogue entries share `CellularPort`. Each root returns
to the launcher with **Back**. A fixed-depth history tracks nested routes.
For example, **Wireless** opened from **Phone** returns to **Phone**, while
**Wireless** opened directly returns to the launcher.

| Root | Route and focus |
| --- | --- |
| Phone | The touch dial pad and keyboard enter digits immediately. Enter dials a nonempty number. Recents and voice-message callbacks fill the dialer for confirmation. |
| Messages | Select a sender and preview to read and reply. New opens the composer or resumes a draft. Menu → Next page cycles through long messages. |
| Mail | The composer opens with recipient focus. Menu → Settings opens SMTP settings. |
| Wireless | Mobile network and Mobile data are independent switches. Advanced opens APN settings. Sync time requests a modem clock check. Voicemail configures unattended answering. Airplane mode requires a restart confirmation. |

The dialer uses a 3 × 4 touch pad. On its numeric input layer, W/E/R,
S/D/F and Z/X/C select 1–9. A/Mic/Q select star, zero and hash. O or
holding the on-screen zero enters a plus sign. A short tap on Del removes
one digit. A long press clears the field. The numeric layer is suspended
when a menu or interruption owns input.

**Phone → Menu → Blocked** lists persisted callers. Selecting an entry
unblocks it. Adding a number from the dialer or ringing-call overlay requires
confirmation. Ordinary active calls expose mute and hang-up only.

**Wireless → Voicemail** holds the enable switch and answer delay.
**Taking message...** shows an **End** action while the modem handles an
unanswered call. **Phone → Menu → Voice messages** shows up to five callers
and local timestamps per page. Each selected message supports local playback,
callback through the dialer and confirmed deletion. Re-resolve the selected
file by name before deletion because a newer message can change list offsets.

The modem service owns the call log, received messages and submission
results. The view owns its unsent draft. Enter switches between navigation
and editing in the SMS and mail fields. Navigation keys are consumed before
the text widget can insert or delete characters. A reply asks for confirmation
before discarding an existing draft.

On a status change, `cellular_page::refresh()` reads a fresh snapshot and
updates visible labels. The host calls `serviceAlerts()` even when an overlay
owns input. Calls temporarily take focus and restore the previous group
and editing state when dismissed. An SMS banner leaves the active page
and the message being read in place. The host controls wake events, tones,
radio policy and restart scheduling.

## Capability ports

The `CellularPort`, `RuntimeFeaturePort`, and `ProtocolProbePort` headers are
the presentation boundary. Port structs are fixed-size snapshots intended to
be copied by the adapter without placing large protocol/config buffers on an
ESP task stack. Implementations must be installed during runtime bootstrap,
not by page code.

The generic pages use existing presentation sources and action sinks for map,
settings, network, chat, team, contacts and extensions. They use the three
ports above where the old UI previously reached platform capability services
directly.

## Verification conditions

1. Verify each adapted page through its catalogue entry and the shared
   Settings shell through its own entry.
2. A state that has an independent entry focus, Back target or destructive
   confirmation is represented as a named route. Chat Compose and Chat
   Conversation each own a source file. The remaining compact routes own
   separate renderer/action branches within their domain page module.
   `screen_app.cpp` remains the common LVGL shell only.
3. A static scan of the generic directory finds no board macro/name, modem
   model, EPD refresh call, hardware random source, or direct tracker/walkie/
   SSTV/USB/probe runtime call.
4. A target build compiles the generic page library and target adapters, then
   links a firmware image successfully.

## Navigation invariants

- **Backspace** is offered to the active non-text route first (`Esc` remains a
  desktop compatibility alias). It exits to the menu only from an entry/root
  route.
- Compose input receives focus when the Compose page is entered. The visible
  `CANCEL` control returns to the parent conversation and preserves the draft.
  `SEND` queues the message and returns to that conversation. Backspace inside
  the editor deletes text rather than discarding a draft.
- Confirmation routes wait for the explicit action, such as **Restart** for
  airplane mode. **Cancel** or **Back** returns to the immediate parent.
- Two capability domains never share route booleans or draft buffers. This is
  particularly important for direct Chat and Team Chat, which can be visited
  in either order during one firmware session.
- The Map viewport owns the tile loader only while the Map app is active. Its
  `Runtime` is destroyed before the generic LVGL root, so the tile timer and
  map children cannot outlive the app page.
