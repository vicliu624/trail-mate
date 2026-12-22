# T-Deck Pro monochrome launcher and display

The T-Deck Pro hosts the reusable [240 × 320 monochrome application
pages](screen_240x320_mono_ui.md). Its `text_shell` owns the launcher,
focus, keyboard shortcuts and native bitmap presentation. The shared
`AppScreen` catalogue owns application availability, identity and lifecycle.
The board owns e-paper transfers and refresh scheduling.

## Home, Apps and categories

The launcher lays out up to nine apps per page in a **3 × 3 grid**.
`launcher_icons.h` supplies a native 32 × 32 one-bit glyph and a short
caption for each known app. Selecting a cell reverses the foreground and
background of both the icon and its label. Use integer pixel coordinates,
black ink and white paper. Keep the icon and font
pixels at their native size. Avoid gradients, shadows and image transforms.

The A7682E build uses this preferred **Home** order with **All** selected.

| Left | Center | Right |
| --- | --- | --- |
| Phone | Messages | Contacts |
| Mail | Map | Mesh chat |
| Tracks | Wireless | Settings |

The shell orders the actual catalogue entries by stable ID. When a capability
is absent, later entries move forward to fill its place. Additional entries
appear on **Apps** pages. Apps without a dedicated glyph retain their
catalogue name and use the fallback glyph. Each entry must remain reachable
exactly once, including on a partially filled final page.

Tap the category selector or choose **Menu → Categories**. Filtering keeps
the catalogue order and starts on the first page of the selected category.
The four choices are **All**, **Phone** for communication apps, **Outdoor**
for maps, tracks, sky plots and geocaching, and **System** for the remaining
apps, including Wireless. Only capabilities in the active catalogue appear.

**Contacts** lists mesh radio peers and routes them to **Mesh chat**.
**Phone** uses telephone numbers and its own recent calls. **Messages**
shows cellular SMS. The [A7682E guide](../targets/tdeck_pro_a7682e_cellular.md)
covers 4G setup, airplane mode and device checks.

### Geometry

All dimensions are in physical pixels on a portrait 240 × 320 display.

| Region | Geometry | Content |
| --- | --- | --- |
| Status bar | Full width, 28 high | Signal bars, carrier or modem state, time and battery. The PCM512A build shows the product name in place of cellular status. |
| Navigation | Full width at `y=28`, rule at `y=54` | Home or Apps tab on the left, page counter in the center and category selector on the right |
| App grid | `x=6`, `y=59`, 228 × 216 | Nine 76 × 72 cells with a 74 × 68 selectable area and a caption below the icon |
| Bottom bar | Full width at `y=278`, 42 high | Prev, Next and Menu. A temporary Walkie indicator can appear over the bar. |

### Input

| Input | Launcher action |
| --- | --- |
| **W / S** | Move up or down a row, preserving the column where possible |
| **A / D** | Move left or right through the entries in reading order |
| **Enter** or a tap | Open the selected application through the shared lifecycle |
| **P / M** | Open Phone or Messages directly when available |
| **Prev / Next** | Move to the previous or next page of the current category, wrapping at either end |
| **$**, the **Home** or **Apps** tab, or **Menu** | Open the launcher menu |
| **C** or the category selector | Open the category menu |
| **H** | Toggle keyboard help |
| **Backspace** | Return focus to the first entry in the selected category |
| **Space** while the saver is visible | Resume the previous page and focus |

Crossing a page boundary changes the visible sheet. Direction keys wrap
through available entries and skip unused cells. Launcher shortcuts apply
only while the menu owns input. A text editor can receive literal W, A, S,
D, P and M. A call or another modal owns its own input group.

Inside a menu, **W/S** moves between 32-pixel rows and **Enter** activates
the selected command. Tap outside or press **Backspace**, **M** or **$** to
dismiss. The launcher uses **T** for Messages inside the menu because **M**
closes an open menu. In ordinary application navigation, **M** and **$**
both open the action menu. The launcher and application menus share the
same focus restoration and outside-tap behavior.

## Applications and state ownership

The four cellular entries share one `CellularPort` and the same modem
runtime. Each entry opens its own root page. The catalogue preserves the
`cellular` ID for existing wireless settings links.

| Entry | Stable ID | Entry point and behavior |
| --- | --- | --- |
| Phone | `phone` | `cellular_page::enter` opens the touch dial pad. Menu provides Recents, number blocking, Voice messages and Wireless. |
| Messages | `sms` | `enterMessages` starts with the inbox. New and Reply open the multiline editor. |
| Mail | `email` | `enterMail` opens the mail editor. Menu → Account opens SMTP settings. |
| Wireless | `cellular` | `enterWireless` provides cellular, data, time, airplane mode, audio, voicemail and APN controls. |

The dialer accepts **W/E/R**, **S/D/F** and **Z/X/C** for the three rows
of digits 1–9. **A/Mic/Q** enters the star, zero and hash keys. **O** or a
long press on the on-screen zero enters a plus sign. The keyboard decoder
also uses this layout when editing the SMS recipient or SMSC. Keyboard
releases retain the mapping used on key-down even across a focus change.

The A7682E runtime enables cellular service and application data by default.
The preferences persist independently. Turning off application data leaves
voice and SMS service available. Airplane mode applies after a confirmed restart and
disables the modem, LoRa, GNSS, Wi-Fi, ESP-NOW and Bluetooth. Disabling
airplane mode requires another restart and restores saved preferences.

The Arduino loop services the modem while another application, a call
overlay or the screen saver owns the foreground. A change in modem status
updates the visible projection without rebuilding an editor. Incoming calls
use a native 48 × 48 monochrome handset, a centered number and context-sensitive
controls. The popup restores the previous input group and editing state on
dismissal. Incoming calls offer Answer, Reject and Block. Active calls
offer microphone mute and hang-up. Optional voicemail handles unanswered
calls only. The default 10-second delay is configurable. The device mutes
its microphone before it answers and plays a Mandarin greeting and tone.
After the greeting completes, it accepts up to one minute of caller audio.
The device stores a ten-message index and up to twenty blocked numbers.
A new SMS uses a dismissible banner and leaves the active route intact.

**Menu → Settings** or **G** opens settings for the active application.
Phone has call settings, Messages owns the SMSC, Mail opens the SMTP
account and Wireless opens mobile data settings. Back restores the calling
page. The [application settings map](screen_240x320_mono_ui.md#application-settings)
lists the settings available to the other apps. The launcher's Settings
entry still opens the complete device settings workflow.

Other catalogue entries continue to use the existing service owners.

- **Map** uses `RuntimeGpsStatusSource`, `RuntimeMapWorkspaceSource` and
  `RuntimeMapActionSink`. **Sky** uses the GPS projection and settings actions.
- **Mesh chat** reads `ChatPresentationSource` through `ChatWorkspaceModel`
  and sends actions through `RuntimeChatActionSink`. **Contacts** validates
  the selected peer and protocol before opening a conversation.
- **Team** reads `TeamUiSnapshotStore` and uses the existing Team reducer,
  pairing port and key store. Team chat has its own presentation source,
  action sink and draft.
- **Settings** uses the shared settings shell. **Network** reads the device
  and mesh status sources.
- **Tracks**, **Walkie**, **SSTV** and **USB disk** use their existing
  runtime contracts for status and actions.
- **Add-ons** uses `ui::runtime::packs` for installed packages and asynchronous
  downloads. **Scanner** uses the protocol probe port. The radio worker
  owns scanning and never changes LVGL objects. Applying a profile requires
  explicit confirmation.

## Screen saver and e-paper refresh

The shared ESP screen-power state preserves the active page and focus.
The e-paper panel retains the clock and unread count while asleep. The
resume hint must be legible at the board's one-bit threshold. Other keys
leave the saver visible and never invoke launcher shortcuts. A modal wake
can dismiss the saver for an incoming call or SMS.

The active launcher checks the clock once a second so a late time fix can
replace **--:--**. Only a changed **HH:MM** invalidates its clock label.
The visible saver receives a clock refresh on a minute boundary. A carrier
time report can establish network time. A retained modem clock can seed an
unset system clock without claiming a fresh network observation.

Redraw on entry, interaction and a change in displayed data. Keep the panel
quiet when pixels have not changed. Each display update uses the existing
shared-SPI coordinator. A full waveform is reserved for panel initialization,
rotation and application entry or exit. Changes in focus, page selection,
status text, dirty area or partial-refresh count must never force a full
waveform.

The display coalesces ordinary changes for 40 ms. Startup and the interval
after a full waveform use a 750 ms settling interval until three seconds of
unchanged pixels have elapsed. The steady-state partial interval is 200 ms.
These intervals belong to the panel driver. They do not delay keyboard
navigation or application state transitions.

## Font policy

The shell uses a 16-pixel GNU Unifont-derived bitmap at native size. Latin
cells are 8 × 16 and wide cells are 16 × 16. The firmware ships a one-bit
English subset. Localized glyphs come from the active downloadable or SD
`font.bin` packs through the existing fallback chain. The `zh-Hans` bundle
provides the `tdeckpro-zh-hans-core` and `tdeckpro-zh-hans-ext` subsets.
Keep the former `tdeckpro_epd` PNG assets out of the launcher.

## Verification

1. Check icon polarity, text legibility and focus with the board's RGB565
   to one-bit conversion. Exercise a full Home page and a partial final
   page, including navigation across both boundaries.
2. Open each available entry. Verify that P and M select their intended
   apps and that the same letters type normally in an editor.
3. Interrupt a draft with a call and verify that focus and text return.
   Check that an SMS banner leaves the foreground route intact.
4. Confirm that Space restores the pre-idle page. Observe a minute rollover
   on the launcher and saver. Check that unchanged time text causes no
   per-second refresh. Check startup and page transitions on physical e-paper.
5. Verify that the standard T-Deck continues to use its own menu presentation.
