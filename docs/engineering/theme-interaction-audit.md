# Interaction audit of custom color themes

This source review covers theme API 3.2. The inventory uses `scripts/theme_sdk.py`, `scripts/theme_layout.py::registry`, `themes/layouts/routes.json` and the C++ consumers. Counts refer to route contracts, including overlays and states sharing the same screen. Availability still depends on `modules/ui_shared/src/ui/app_catalog_builder.cpp`, feature flags, hardware and runtime state.

| Profile number | Target | Routes | Input mode | Layout | Style only | No consumer found | Fixed |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | tdeck_full | 61 | 41 | 16 | 0 | 0 | 4 |
| 3 | pager_compact_sx1262 | 61 | 41 | 16 | 0 | 0 | 4 |
| 4 | pager_compact_lr1121 | 61 | 41 | 16 | 0 | 0 | 4 |
| 7 | tab5_touch | 59 | 38 | 17 | 0 | 0 | 4 |
| 8 | p4_tft_touch | 62 | 41 | 17 | 0 | 0 | 4 |
| 9 | p4_amoled_touch | 62 | 41 | 17 | 0 | 0 | 4 |
| All | Distinct union | 62 | 41 | 17 | 0 | 0 | 4 |

## Scope

- Input means a choice of navigation mechanics implemented by the firmware. The launcher and 40 opt-in `interaction` routes have input modes. `tests/theme_parity/color/interactions.py` drives the latter with identical-palette packages on T-Deck, in both layout slots. Both Pager radios run the same 40 routes with keys and the wheel. For the exact set on each target use `interaction_routes` in `targets.json`. The other 17 adaptable routes support placement of existing components. No theme can register handlers, redefine hardware keys or change the navigation graph.
- Layout means the implementation can reposition at least one existing element. This includes a moved label or header. Counts do not imply whole-page redesigns. Result capacity in probe views and scrolling in diagnostics can affect interaction indirectly.
- All non-fixed routes have a consumer. Some implement only part of their nominal grouping, particularly Wi-Fi selection and extension views. Reachability on every board and every state is untested here.
- Styling is shared across routes through `modules/ui_shared/include/ui/theme/design_style.h` and `draw_bindings.h`. Colors, strokes, icons, decorative meters and bubble tails do not create new input. `chat_conversation_components.cpp::arrange_content` and `create_meta_chip` also affect metadata order and sender initials.
- `scripts/theme_layout.py::compile_page` keeps standard flow axes and atomic slot groups. Only `chat.compose`, `team.compose` and `themes.activate` expose pairs with independent visual order. Check `screens/chat/chat_compose_layout.cpp` and `chat_compose_components.cpp::syncFocusOrder`, plus `screens/extensions/extensions_page_runtime.cpp::sync_focus_group`. The firmware owns the focus groups in both variants.
- Fixed entries require native placement. The foreground overlay routes share `widgets/busy_overlay.cpp::arrange`. Settings dialogs use `modules/ui_shared/include/ui/screens/settings/settings_modal_layout.h`.

## Interaction review

The regression compares entry screens (the opened menu for categories), then replays keypad, pointer and wheel actions across packages and layout slots. For a separate category-only check the three closed Settings views must be identical and the open menus distinct. Compare the selected data as well as the pixels. A changing unread queue must preserve the focused thread, an invalid observation cannot win a recent-peer search and an extension type filter must open the correct package. The six directories still share row and grid conventions. The actions below now address a different user task on each screen.

The draft review starts at the first line. A long draft may require scrolling to see a change near the end, and scroll boundaries can cut through a line. Command digits appear only when focus enters the column. Its keyboard control returns to text entry. The route tests exercise the offline photo placeholder only. Test actual images and long translated labels separately.

## Hardware constraints

- `tdeck_full` uses hybrid input and a 4 by 4 maximum. Both Pager profiles use encoder-first input, a 6 by 4 grid maximum and up to eight icons in a single rail. Large touch profiles allow 6 by 6. Rail always has one row and list one column with at least two rows. The new modes exclude split side panels. Rail supports a single title above or below the strip, with a clock area and scroll arrows. Rail and list exclude book decoration. See `scripts/theme_layout.py::dashboard`, `scripts/theme_design.py` and `menu/menu_profile.cpp`.
- `menu/menu_layout.cpp::menuButtonKeyCallback` and `modules/ui_shared/include/ui/menu/launcher_design.h::key_step` implement arrow and WASD navigation. List uses left and right for a page-sized step. Rail uses left and right for adjacent items. Pages keeps the focused column for vertical movement. `focus_changed` and `settle` handle alignment after focus and scrolling.
- T-Deck supports touch and keyboard in `variants/tdeck/envs/tdeck.ini`. With the widget feed available, a rail reserves the leftmost 16 pixels for opening it, leaving other horizontal drags to the rail. The keyboard can also open the feed at the relevant left boundary.
- Both Pager variants use `variants/lilygo_tlora_pager/pins_arduino.h` and the same compile-time family in `variants/lilygo_tlora_pager/envs/tlora_pager.ini`. They have rotary and keyboard input. V toggles widgets. In the feed the encoder changes widgets and its press activates. Outside it, LVGL handles the rotary focus sequence. The rail and pages do not introduce touch hardware or new encoder bindings. See `input/pager_navigation.cpp::prepare_group`, `handle_key` and `platform/esp/arduino_common/src/LV_Helper_v9.cpp`.
- `menu/menu_dashboard.cpp::dashboard_enabled` preserves the firmware feed on T-Deck and both Pagers. A design cannot hide it there. Large touch docks also need sufficient width. `widgets/ime/ime_widget.cpp::init` selects the compact IME when a hardware keyboard is available.

## Source inventory

Paths in the table start at `modules/ui_shared/src/ui/` except `include/` paths, which start at `modules/ui_shared/`. The line points to a relevant consumer. Follow the named symbol if the source has moved.

| ID | SDK route | Profiles | Class | Observable scope | Source and symbol |
| ---: | --- | --- | --- | --- | --- |
| 1 | `shell.dashboard` | all | Input | Grid retains ordinary navigation. Rail changes the scrolling axis. List changes the horizontal key step. Pages aligns whole screens and follows the focused column. | `menu/menu_layout.cpp#L510` `menuButtonKeyCallback` |
| 2 | `map.workspace` | all | Input | Use an expandable control strip, a two-column palette or a vertical rail. U opens tools. Pan, zoom and route actions stay with the map. | `screens/gps/gps_page_runtime.cpp#L4316` `create_map_control_bar` |
| 3 | `chat.inbox` | all | Input | `preview` opens one snippet and N cycles unread threads. `tiles` uses 1, 2 and 3 for All, Unread and Read. `ledger` jumps to first, largest and last unread with 1, 2 and 3. | `screens/chat/inbox_navigation.inc` |
| 4 | `chat.conversation` | all | Input | Read in message steps, one card per page or a compact log with line steps. Keep the failed and unverified states. | `screens/chat/chat_conversation_layout.cpp#L130` `create_conversation_base` |
| 5 | `chat.compose` | all | Input | Open a tray, review the read-only draft or navigate a command column. Send uses the real action. | `screens/chat/compose_interaction.inc` |
| 6 | `settings.option_list` | all | Input | `inspect` folds a focused value with Space or the status strip. `tiles` steps in two columns and pages with brackets or the footer. `ledger` focuses a numbered row for separate confirmation. | `screens/settings/settings_page_components.cpp` |
| 7 | `settings.filters` | all | Input | `switcher` browses a horizontal strip with live preview. `tabs` uses two columns and remembers an option per category. `commands` numbers the currently available categories. | `screens/settings/settings_page_input.cpp` |
| 8 | `extensions.list` | all | Input | `preview` uses R to skip blocked entries. `tiles` uses K to isolate the current package type. `ledger` uses S to compare archive sizes to the chosen package. | `screens/extensions/extension_interaction.inc` |
| 9 | `extensions.detail` | all | Input | Read continuous sections, switch sections or use a command column. Back receives initial focus. | `screens/extensions/extension_interaction.inc` |
| 10 | `themes.activate` | all | Input | Inspect shows the request and checks the pending value with I. Pages cycles through the review cards. Numbered uses 1 to focus Cancel and 2 to focus Confirm. | `screens/extensions/theme_chooser.inc` |
| 11 | `shell.status_bar` | all | Layout | Reverse the common top bar and adjust spacing on screens using that widget. | `widgets/top_bar.cpp#L156` `top_bar_init` |
| 31 | `shell.boot` | all | Layout | Align the boot diagnostic line above or below the splash. | `ui_boot.cpp#L168` `show` |
| 32 | `shell.navigation` | all | Fixed | Native only. Global routing, Back and shortcut dispatch remain with firmware. | `include/ui/theme/layout_reader.h` `wire::legal` |
| 33 | `shell.screen_saver` | all | Layout | Move the unlock hint relative to the time and unread labels. Unlock behavior stays fixed. | `components/screen_saver_overlay.cpp#L157` `show` |
| 35 | `feedback.message` | all | Layout | Reverse the severity icon and message. | `widgets/system_notification.cpp#L189` `SystemNotification::show` |
| 36 | `overlay.progress` | all | Layout | Move the progress bar relative to title and detail for ordinary determinate progress. | `widgets/busy_overlay.cpp#L298` `set_progress` |
| 37 | `overlay.pairing` | all | Layout | Move device identity relative to status. PIN and dismissal remain controlled by pairing. | `widgets/ble_pairing_popup.cpp#L175` `BlePairingPopup::applyLayout` |
| 38 | `overlay.call` | all | Layout | Move the call status relative to peer identity. Call keys stay attached to the root. | `widgets/reticulum_call_overlay.cpp#L382` `enter_page` |
| 39 | `input.ime` | all | Input | Choose an input tool in one row, a palette or a shortcut menu. Password fields keep normal input. | `widgets/ime/input_tools.inc` |
| 40 | `input.candidates` | all | Input | Browse one strip, page a matrix or choose a numbered symbol or emoji. This does not alter the Pinyin engine. | `widgets/text_candidate_picker.cpp` |
| 41 | `input.secret` | all | Input | Enter or review a masked field using side actions, boundary jumps or numbered focus. | `screens/settings/field_controls.inc` |
| 42 | `contacts.list` | all | Input | `preview` uses R to locate the most recently heard peer. `tiles` uses the visible cell numbers and page controls. `ledger` switches between last activity and IDs with T. | `screens/contacts/contacts_interaction.inc` |
| 43 | `contacts.detail` | all | Input | Inspect adjacent peers, switch identity and position or select actions. Native map remains available. | `screens/contacts/contacts_interaction.inc` |
| 44 | `team.status` | all | Input | Expand the roster, turn information pages or open a command rail. | `screens/team/team_page_interaction.h` |
| 45 | `team.member_detail` | all | Input | Expand device info, switch sections or open commands. Member operations keep native confirmation. | `screens/team/team_page_interaction.h` |
| 46 | `team.compose` | all | Input | Use the draft interactions independently for TEAM with peer zero. Keep the existing auxiliary action. | `screens/chat/compose_interaction.inc` |
| 47 | `team.confirm` | all | Layout | Move the warning and actions in leave or kick flows. The cancel-first safety path stays in firmware. | `screens/team/team_page_components.cpp#L1577` `handle_leave` |
| 48 | `map.route_detail` | all | Input | Stack route layers, switch tabs or select a numbered layer. Preserve viewport and zoom. | `screens/gps/gps_page_runtime.cpp` |
| 49 | `gps.status` | all | Input | Expand a field, switch instruments or select one of six live rows. Keep the selection across fix changes. | `screens/gps/gps_page_runtime.cpp` |
| 50 | `gps.sky_plot` | all | Input | Select a marker with a side readout, navigate a spatial reticle or page through signal rows. Enter switches views. Back restores the selected satellite. | `screens/gnss/gnss_skyplot_page_runtime.cpp#L1349` `ui_gnss_skyplot_create` |
| 51 | `tracker.status` | all | Input | Inspect one file, browse a two-column shelf or focus recording by command before activation. | `screens/tracker/tracker_interaction.inc` |
| 52 | `tracker.confirm_stop` | all | Fixed | Reserved. The color tracker calls the stop service directly. The separate delete dialog is route 86. | `screens/tracker/tracker_page_components.cpp` `on_start_stop_clicked` |
| 53 | `network.status` | all | Input | `preview` uses W to find a Web entry and return. `tiles` uses G to isolate the current service group. `ledger` uses X to switch between names and full addresses. | `screens/network/network_page_shell.cpp` |
| 54 | `network.detail` | all | Input | Read by partial screen, full viewport or line. Toggle browser tools without changing history. | `screens/network/network_page_shell.cpp` |
| 55 | `protocol_probe.overview` | all | Input | Inspect expands the current observation without leaving the list. Pages turns four-result pages while keeping the cell where possible. Numbered jumps to observations 1–8. | `screens/energy_sweep/probe_interaction.inc` |
| 56 | `protocol_probe.detail` | all | Input | Inspect switches observations while reading. Pages switches between profile and signal evidence. Numbered uses 1 and 2 for fields and 3 to focus Review. | `screens/energy_sweep/probe_interaction.inc` |
| 57 | `protocol_probe.confirm_apply` | all | Layout | Move the summary and action pair as units. The dialog keeps Cancel focused first. | `screens/energy_sweep/energy_sweep_page_runtime.cpp#L1685` `open_confirmation` |
| 58 | `settings.option_detail` | all | Input | Inspect uses S to return to the checked choice or steps through GPS lines. Pages moves by four entries or a GPS field group. Numbered focuses choices or diagnostic lines by number. Add `choice_layout` to independently pin the saved value, show tiles or use a dense list. | `screens/settings/choice_navigation.inc` |
| 59 | `settings.editor` | all | Input | Navigate a draft by side actions, text segments or numbered focus. Manual time keeps its existing controls. | `screens/settings/field_controls.inc` |
| 60 | `settings.wifi_scan` | all | Input | Inspect uses S to return to the checked network. Pages uses [ and ] to turn four-network pages. Numbered uses 1–9 to focus a network without connecting. Add `choice_layout` to independently pin the saved value, show tiles or use a dense list. | `screens/settings/choice_navigation.inc` |
| 61 | `settings.wifi_connect` | all | Input | Edit an SSID with side actions, segment review or numbered focus. The password uses input.secret. | `screens/settings/field_controls.inc` |
| 62 | `settings.maintenance` | all | Layout | Move content and heading for the firmware maintenance category. | `screens/settings/settings_page_components.cpp#L4332` `commit_list_transaction` |
| 63 | `settings.confirm` | all | Layout | Move warning and actions on the reset modal. Cancel retains initial focus. | `screens/settings/settings_page_components.cpp#L2924` `open_factory_reset_modal` |
| 66 | `extensions.install_progress` | all | Layout | Reorder title versus installation status and value in the shared overlay. | `widgets/busy_overlay.cpp#L249` `arrange` |
| 67 | `themes.preview` | all | Input | Inspect switches between the current plan and requested change with I. Pages pages between the candidate, next start and layout. Numbered uses numbers to focus Back, Use theme and eligible removal. | `screens/extensions/theme_chooser.inc` |
| 68 | `themes.revert_builtin` | all | Input | Inspect inspects the planned change to Default before selecting it. Pages compares the selected release and the boot plan. Numbered uses 2 to focus Use Default. | `screens/extensions/theme_chooser.inc` |
| 69 | `usb_storage.status` | all | Input | Inspect USB status, page through guidance or jump to a readout. No extra storage action. | `screens/usb/usb_views.inc` |
| 70 | `usb_storage.confirm` | all | Fixed | Reserved. The color USB page starts and stops the service without a separate dialog. | `screens/usb/usb_page_runtime.cpp` |
| 71 | `walkie.status` | all | Input | Inspect frequency and level, page or number readouts. Preserve the press and release path. | `screens/walkie_talkie/walkie_readouts.inc` |
| 72 | `sstv.status` | all | Input | Inspect an image or meter, turn a page or navigate by number. Keep the original RX button. | `screens/sstv/sstv_readouts.inc` |
| 73 | `calculator.main` | 1,3,4,8,9 | Input | Preview a draft, swap the operator bank or recover the previous expression. | `screens/calculator/calculator_page_runtime.cpp` |
| 74 | `device.shutdown.confirm` | all | Layout | Move shutdown summary and buttons. The shutdown action remains protected. | `app_catalog_builder.cpp#L427` `power_off_enter` |
| 75 | `node_info.summary` | all | Input | Switch between identity and coordinates, page through radio details or select numbered fields. The two markers and distance label share the visible map area. | `screens/node_info/node_info_summary.inc` |
| 76 | `agenda.list` | all | Input | Move by day, select a weekday or navigate calendar months and numbered entries. | `screens/agenda/agenda_interaction.inc` |
| 77 | `music.player` | 1,3,4,8,9 | Input | Control ten-second skips, browse and confirm a track or jump to a quarter of the duration. | `screens/music/music_page_input.cpp` |
| 78 | `geocaching.list` | 1,3,4,8,9 | Input | Read the current hint, turn four-item pages with selection retention or choose the source and item by command. | `screens/geocaching/geocaching_interaction.inc` |
| 79 | `companion.c6.status` | 7,8,9 | Layout | Move the C6 download row against the status row if both settings are available. | `screens/settings/settings_page_components.cpp#L4452` `build_item_list` |
| 80 | `overlay.toast` | all | Fixed | Direct widget test for info, success and error. Firmware keeps placement and lifetime. | `widgets/toast/toast_widget.cpp` `Toast::show` |
| 81 | `overlay.ping` | all | Layout | Move the indicator versus message for the ping slot of the shared overlay. | `widgets/foreground_operation_overlay.cpp#L174` `sync_overlay` |
| 82 | `overlay.busy` | all | Layout | Move the busy indicator relative to the message. | `widgets/busy_overlay.cpp#L272` `show` |
| 83 | `team.members` | all | Input | `preview` jumps to the leader with L. `tiles` uses N to cycle members heard within five minutes. `ledger` uses O for the oldest known observation. | `screens/team/team_page_lvgl_renderer.cpp` |
| 86 | `tracker.confirm_delete` | all | Layout | Reverse the track deletion modal body. This is distinct from the fixed stop confirmation. | `screens/tracker/tracker_page_components.cpp#L3583` `open_delete_confirm_modal` |
