# Interaction audit of custom color themes

This source review covers theme API 3.2. The inventory uses `scripts/theme_sdk.py`, `scripts/theme_layout.py::registry`, `themes/layouts/routes.json` and the C++ consumers. Counts refer to route contracts, including overlays and states sharing the same screen. Availability still depends on `modules/ui_shared/src/ui/app_catalog_builder.cpp`, feature flags, hardware and runtime state.

| Profile number | Target | Routes | Input mode | Layout | Style only | No consumer found | Fixed |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | tdeck_full | 61 | 6 | 51 | 0 | 0 | 4 |
| 3 | pager_compact_sx1262 | 61 | 6 | 51 | 0 | 0 | 4 |
| 4 | pager_compact_lr1121 | 61 | 6 | 51 | 0 | 0 | 4 |
| 7 | tab5_touch | 59 | 6 | 49 | 0 | 0 | 4 |
| 8 | p4_tft_touch | 62 | 6 | 52 | 0 | 0 | 4 |
| 9 | p4_amoled_touch | 62 | 6 | 52 | 0 | 0 | 4 |
| All | Distinct union | 62 | 6 | 52 | 0 | 0 | 4 |

## Scope

- Input means a choice of navigation mechanics implemented by the firmware. Besides the launcher, the five opt-in `interaction` routes are Sky Plot, Map, Inbox, Conversation and Settings List. The latter five have signed T-Deck input tests with three identical-palette packages in `tests/theme_parity/color/interactions.py`. The other 52 adaptable routes support placement of existing components. No theme can register handlers, redefine hardware keys or change the navigation graph.
- Layout means the implementation can reposition at least one existing element. This includes a moved label or header. Counts do not imply whole-page redesigns. Result capacity in probe views and scrolling in diagnostics can affect interaction indirectly.
- All non-fixed routes have a consumer. Some implement only part of their nominal grouping, particularly settings filters, Wi-Fi selection and extension views. Reachability on every board and every state is untested here.
- Styling is shared across routes through `modules/ui_shared/include/ui/theme/design_style.h` and `draw_bindings.h`. Colors, strokes, icons, decorative meters and bubble tails do not create new input. `chat_conversation_components.cpp::arrange_content` and `create_meta_chip` also affect metadata order and sender initials.
- `scripts/theme_layout.py::compile_page` keeps standard flow axes and atomic slot groups. Only `chat.compose`, `team.compose` and `themes.activate` expose pairs with independent visual order. Check `screens/chat/chat_compose_layout.cpp` and `chat_compose_components.cpp::syncFocusOrder`, plus `screens/extensions/extensions_page_runtime.cpp::sync_focus_group`. The firmware owns the focus groups in both variants.
- Fixed entries require native placement. The foreground overlay routes share `widgets/busy_overlay.cpp::arrange`. Settings dialogs use `modules/ui_shared/include/ui/screens/settings/settings_modal_layout.h`.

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
| Input | Use an expandable control strip, a two-column palette or a vertical rail. U opens tools. Pan, zoom and route actions stay with the map. || 2 | `map.workspace` | all | Layout | Move the zoom cluster as one unit. Zoom polarity and map gestures stay fixed. | `screens/gps/gps_page_runtime.cpp#L4316` `create_map_control_bar` |
| Input | Expand the selected preview, navigate a two-column set or page through compact records. Preserve unread-first order. || 3 | `chat.inbox` | all | Layout | Move the message header before or after the list. Existing filters and shortcuts stay attached. | `screens/chat/chat_message_list_components.cpp#L427` `ChatMessageListScreen::ChatMessageListScreen` |
| Input | Read in message steps, one card per page or a compact log with line steps. Keep the failed and unverified states. || 4 | `chat.conversation` | all | Layout | Move the compose strip relative to messages. Chat metadata, initials and alignment can also change. | `screens/chat/chat_conversation_layout.cpp#L130` `create_conversation_base` |
| 5 | `chat.compose` | all | Layout | Move the editor and action bar, exchange Send and Cancel visually. Position and the hardware focus sequence stay fixed. | `include/ui/screens/chat/chat_compose_route.h#L12` `editor_layout` |
| Input | Inspect the focused value, navigate a two-column grid or page through a dense list. Editors and maintenance keep their own protections. || 6 | `settings.option_list` | all | Layout | Move settings content relative to the header and adjust row spacing. | `screens/settings/settings_page_components.cpp#L4332` `commit_list_transaction` |
| 7 | `settings.filters` | all | Layout | Move the Menu anchor left or right. The filter list and input mapping stay intact. | `screens/settings/settings_page_input.cpp#L123` `init` |
| 8 | `extensions.list` | all | Layout | Reverse the shared header card and body host. The filter panel is outside this container. | `screens/extensions/extensions_page_runtime.cpp#L532` `commit_body_transaction` |
| 9 | `extensions.detail` | all | Layout | Reverse the shared header card and body host. Signature and installation state stay together in firmware. | `screens/extensions/extensions_page_runtime.cpp#L532` `commit_body_transaction` |
| 10 | `themes.activate` | all | Layout | Order the confirm and cancel pair, optionally side by side. Back retains default focus. | `screens/extensions/extensions_page_runtime.cpp#L585` `commit_body_transaction` |
| 11 | `shell.status_bar` | all | Layout | Reverse the common top bar and adjust spacing on screens using that widget. | `widgets/top_bar.cpp#L156` `top_bar_init` |
| 31 | `shell.boot` | all | Layout | Align the boot diagnostic line above or below the splash. | `ui_boot.cpp#L168` `show` |
| 32 | `shell.navigation` | all | Fixed | Native only. Global routing, Back and shortcut dispatch remain with firmware. | `include/ui/theme/layout_reader.h` `wire::legal` |
| 33 | `shell.screen_saver` | all | Layout | Move the unlock hint relative to the time and unread labels. Unlock behavior stays fixed. | `components/screen_saver_overlay.cpp#L157` `show` |
| 35 | `feedback.message` | all | Layout | Reverse the severity icon and message. | `widgets/system_notification.cpp#L189` `SystemNotification::show` |
| 36 | `overlay.progress` | all | Layout | Move the progress bar relative to title and detail for ordinary determinate progress. | `widgets/busy_overlay.cpp#L298` `set_progress` |
| 37 | `overlay.pairing` | all | Layout | Move device identity relative to status. PIN and dismissal remain controlled by pairing. | `widgets/ble_pairing_popup.cpp#L175` `BlePairingPopup::applyLayout` |
| 38 | `overlay.call` | all | Layout | Move the call status relative to peer identity. Call keys stay attached to the root. | `widgets/reticulum_call_overlay.cpp#L382` `enter_page` |
| 39 | `input.ime` | all | Layout | Reverse the compact input row, or move the software keyboard on eligible touch profiles. Key meanings stay fixed. | `widgets/ime/ime_widget.cpp#L405` `ImeWidget::init_compact_ui` |
| 40 | `input.candidates` | all | Layout | Move the candidate header relative to the grid. Selection logic stays fixed. | `widgets/text_candidate_picker.cpp#L1015` `open_text_candidate_picker` |
| 41 | `input.secret` | all | Layout | Move the masked editor and actions. Text masking and submission are unchanged. | `screens/settings/settings_page_components.cpp#L2215` `open_text_modal` |
| 42 | `contacts.list` | all | Layout | Move the header against the contacts list. | `screens/contacts/contacts_page_runtime.cpp#L506` `enter` |
| 43 | `contacts.detail` | all | Layout | Move the identity header and content host. The embedded map keeps its controls. | `screens/contacts/contacts_page_components.cpp#L2117` `open_reticulum_node_info_screen` |
| 44 | `team.status` | all | Layout | Reverse summary body and actions on ordinary team subpages. | `screens/team/team_page_components.cpp#L1796` `render_page` |
| 45 | `team.member_detail` | all | Layout | Reverse the member body and its action block. | `screens/team/team_page_components.cpp#L1794` `render_page` |
| 46 | `team.compose` | all | Layout | Use the chat editor layout for TEAM with peer zero. The same fixed input callbacks apply. | `include/ui/screens/chat/chat_compose_route.h#L12` `editor_layout` |
| 47 | `team.confirm` | all | Layout | Move the warning and actions in leave or kick flows. The cancel-first safety path stays in firmware. | `screens/team/team_page_components.cpp#L1577` `handle_leave` |
| 48 | `map.route_detail` | all | Layout | Reposition elevation, altitude and the image strip inside the map viewport. | `screens/gps/gps_page_runtime.cpp#L1540` `sync_map_route_image_strip` |
| 49 | `gps.status` | all | Layout | Move GPS summary relative to position and satellites. | `screens/gps/gps_page_runtime.cpp#L4543` `create_gps_status_content` |
| Input | Select a marker with a side readout, navigate a spatial reticle or page through signal rows. Enter switches views. Back restores the selected satellite. || 50 | `gps.sky_plot` | all | Layout | Move the satellite summary against the plot. Compact screens reposition the overlay and trigger. | `screens/gnss/gnss_skyplot_page_runtime.cpp#L1349` `ui_gnss_skyplot_create` |
| 51 | `tracker.status` | all | Layout | Move the recording control bar relative to tracker content. | `screens/tracker/tracker_page_components.cpp#L3705` `init_page` |
| 52 | `tracker.confirm_stop` | all | Fixed | Native only. Stop-recording confirmation stays in firmware. | `include/ui/theme/layout_reader.h` `wire::legal` |
| 53 | `network.status` | all | Layout | Move the directory list relative to its summary. | `screens/network/network_page_shell.cpp#L5561` `enter` |
| 54 | `network.detail` | all | Layout | Reverse the browser panel and adjust spacing. Existing browser navigation remains. | `screens/network/network_page_shell.cpp#L5350` `create_browser_panel` |
| 55 | `protocol_probe.overview` | all | Layout | Move the top bar. Available height can indirectly change visible rows and result focus membership. | `screens/energy_sweep/energy_sweep_page_runtime.cpp#L490` `resolve_layout` |
| 56 | `protocol_probe.detail` | all | Layout | Move the action bar on the same results view. Row capacity can change. The probe event mapping stays fixed. | `screens/energy_sweep/energy_sweep_page_runtime.cpp#L2176` `build_bottom_bar` |
| 57 | `protocol_probe.confirm_apply` | all | Layout | Move the summary and action pair as units. The dialog keeps Cancel focused first. | `screens/energy_sweep/energy_sweep_page_runtime.cpp#L1685` `open_confirmation` |
| 58 | `settings.option_detail` | all | Layout | Move diagnostic actions or Back. A themed diagnostic panel also permits vertical overflow scrolling. | `screens/settings/settings_page_components.cpp#L3064` `open_gps_diagnostics_modal` |
| 59 | `settings.editor` | all | Layout | Move text or manual-time controls and their action row. | `screens/settings/settings_page_components.cpp#L2217` `open_text_modal` |
| 60 | `settings.wifi_scan` | all | Layout | Move Back in the Wi-Fi network choices. The network scan itself stays unchanged. | `screens/settings/settings_page_components.cpp#L3554` `open_option_modal` |
| 61 | `settings.wifi_connect` | all | Layout | Move the SSID input and action row. Password handling follows the protected editor. | `screens/settings/settings_page_components.cpp#L2216` `open_text_modal` |
| 62 | `settings.maintenance` | all | Layout | Move content and heading for the firmware maintenance category. | `screens/settings/settings_page_components.cpp#L4332` `commit_list_transaction` |
| 63 | `settings.confirm` | all | Layout | Move warning and actions on the reset modal. Cancel retains initial focus. | `screens/settings/settings_page_components.cpp#L2924` `open_factory_reset_modal` |
| 66 | `extensions.install_progress` | all | Layout | Reorder title versus installation status and value in the shared overlay. | `widgets/busy_overlay.cpp#L249` `arrange` |
| 67 | `themes.preview` | all | Layout | Move the activation pair relative to content on the Theme screen when not selected. | `screens/extensions/extensions_page_runtime.cpp#L578` `commit_body_transaction` |
| 68 | `themes.revert_builtin` | all | Layout | Move the same pair on the selected Theme screen. This does not add a new confirmation flow. | `screens/extensions/extensions_page_runtime.cpp#L578` `commit_body_transaction` |
| 69 | `usb_storage.status` | all | Layout | Reverse the USB status page root. | `screens/usb/usb_page_runtime.cpp#L235` `enter` |
| 70 | `usb_storage.confirm` | all | Fixed | Native only. USB confirmation stays in firmware. | `include/ui/theme/layout_reader.h` `wire::legal` |
| 71 | `walkie.status` | all | Layout | Reverse the walkie-talkie page root. Radio controls retain their behavior. | `screens/walkie_talkie/walkie_talkie_page_runtime.cpp#L479` `enter` |
| 72 | `sstv.status` | all | Layout | Move the SSTV top bar relative to the main area. | `screens/sstv/sstv_page_runtime.cpp#L499` `build_main_area` |
| 73 | `calculator.main` | 1,3,4,8,9 | Layout | Move the result display above or below the keypad. Key meanings stay unchanged. | `screens/calculator/calculator_page_layout.cpp#L71` `resolve` |
| 74 | `device.shutdown.confirm` | all | Layout | Move shutdown summary and buttons. The shutdown action remains protected. | `app_catalog_builder.cpp#L427` `power_off_enter` |
| 75 | `node_info.summary` | all | Layout | Move the identity label relative to location information. | `screens/node_info/node_info_page_components.cpp#L1518` `position_overlay_widgets` |
| 76 | `agenda.list` | all | Layout | Move the agenda header relative to the body. | `screens/agenda/agenda_page_components.cpp#L329` `create` |
| 77 | `music.player` | 1,3,4,8,9 | Layout | Move playback controls relative to content and progress. | `screens/music/music_page_layout.cpp#L138` `now_playing` |
| 78 | `geocaching.list` | 1,3,4,8,9 | Layout | Move the action footer before or after the cache list. | `screens/geocaching/geocaching_page_shell.cpp#L1248` `enter` |
| 79 | `companion.c6.status` | 7,8,9 | Layout | Move the C6 download row against the status row if both settings are available. | `screens/settings/settings_page_components.cpp#L4452` `build_item_list` |
| 80 | `overlay.toast` | all | Fixed | Native only. Toast placement and lifetime stay in firmware. | `include/ui/theme/layout_reader.h` `wire::legal` |
| 81 | `overlay.ping` | all | Layout | Move the indicator versus message for the ping slot of the shared overlay. | `widgets/foreground_operation_overlay.cpp#L174` `sync_overlay` |
| 82 | `overlay.busy` | all | Layout | Move the busy indicator relative to the message. | `widgets/busy_overlay.cpp#L272` `show` |
| 83 | `team.members` | all | Layout | Move the members header against the list. The shared team host resets its other layouts. | `screens/team/team_page_components.cpp#L1793` `render_page` |
| 86 | `tracker.confirm_delete` | all | Layout | Reverse the track deletion modal body. This is distinct from the fixed stop confirmation. | `screens/tracker/tracker_page_components.cpp#L3583` `open_delete_confirm_modal` |
