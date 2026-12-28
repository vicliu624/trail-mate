# Communication entry points

Start with the product that compiles the code. Identical-looking pages can have different presenters, runtime lifetimes and input devices. The [client matrix](CHAT_CLIENT_ENTRY_POINTS.md), [position matrix](POSITION_ENTRY_POINTS.md) and [Team and notification matrix](TEAM_AND_NOTIFICATION_ENTRIES.md) describe the operations behind these entry points.

## Build and ownership matrix

| Product | Build authority and runtime | Source of truth and user entry |
| --- | --- | --- |
| ESP Arduino | Root `platformio.ini`, board environment, `platform/esp/arduino_common/configure_sources.py`, `AppContext`, protocol factory | The selected Mesh backend feeds `ChatService`. SD v2 backs chat. The common LVGL workspace handles selection, drafts, retry and visible reads. Watch keeps its compact presenter and carries the complete selected address through delayed input. |
| ESP-IDF | `builds/esp_idf/ESP_IDF_COMPONENT_SOURCES.cmake`, `apps/esp32_lvgl/src/esp32_lvgl_idf_app_facade_runtime.cpp` | `createIdfChatStore` selects the deferred store or RAM. The facade pumps chat and Team separately. The null radio cannot transmit. The 240×320 shell owns its view bindings and uses the shared workspace and Team history. |
| GAT562 and T-Echo Lite | `builds/pio_nrf52/platformio.ini`, `apps/nrf52_node`, `platform/nrf52/protocol` and `platform/nrf52/runtime` | Internal FS persists the chat journal. Mono carries the selected peer and the visible incoming boundary. The adapter declares actual send capabilities. A broadcast-only MeshCore frame cannot represent a direct recipient. |
| Cardputer Zero and Linux LVGL | `builds/linux_cmake`, `apps/linux_cardputer_zero`, `apps/linux_lvgl`, `cmake/TrailMateLinuxSources.cmake` | `LinuxAppServices` owns the worker, SQLite history and notice delivery. Both color shells consume the same workspace. `cmake/TrailMateLinuxAprs.cmake` adds the radio worker, journal and UV-K10 Pro integration where enabled. |
| uConsole | `apps/linux_uconsole_gtk/CMakeLists.txt`, GTK and SDL targets, `platform/linux/uconsole/src/uconsole_desktop_shell.cpp` | Both presenters use one shell. The chat and dashboard models read native history. Only the active unobscured chat surface can acknowledge the displayed tail. The launchers and the headless descriptor tests have distinct roles. |
| Simulator and web preview | `apps/linux_sim_shell/CMakeLists.txt`, `tools/web_simulator/preview_facade.cpp` | The simulator binds executable contract tests. The preview supplies an in-memory radio and model. Its sends and synthetic data provide no evidence of hardware delivery. |
| HostLink, automation and phone bridges | `platform/esp/arduino_common/src/hostlink`, `chat/usecase/auto_reply_observer.h`, target phone facades | The USB command holds the addressed recipient or Team generation through dequeue. Only enabled targets expose an ingress. The normal Arduino source filter excludes the phone BLE implementation. A radio link to an external APRS device has a separate owner. |

## Message and state transitions

1. Interpret a native transfer at its adapter. A transfer can carry independent evidence about a peer, a position and a delivery. `communication::business::disposition` selects conversation, observation, request or evidence semantics for each atomic message.
2. Bind both the network owner and the complete native recipient before taking an action. `ConversationRequest` carries the operation and optional peer key. Recheck the selected key, capability, channel policy and current owner at dispatch. A history can be readable while the route is offline. Opening a draft never authorizes a future send.
3. A successful local submission establishes a local receipt. Match later results to the exact submission and network. The store sequence is private to history. It cannot stand in for an on-air message number, delivery receipt or destination.
4. On receive, `ChatMessageLedger::recordIncoming` delegates storage to the configured store. Only insertion produces `onCommittedMessage`. Late writes retain their original message, peer and metadata. A durable duplicate may satisfy custody without a second notification. A failed or pending write cannot create a new badge.
5. The presenter requests a page, renders it and confirms the most recent visible incoming row. An empty, stale, mismatched or older page cannot clear newer mail. RAM, Internal FS, SQLite and SD validate the cutoff and return the remaining count. A storage failure preserves the previous visible state. Voice uses only the rendered clip references.
6. APRS retains both local and remote identities. The async worker owns its read ticket and journal. Team retains the full team identifier and tracks counted incoming rows across snapshot failures. These adapters contribute to the same conversation, unread and notification workflows while keeping their native durability policies.
7. Peer observations, designated markers, local GNSS, station sites and track samples use their own provenance and time. The location policy evaluates the requested use before publication. A request for a peer location can be valid without a local fix. A selected meeting place cannot replace a member position.

## Extension test

The protocol declarations in `mesh_protocol_traits.h` own wire numbers, business owners, channel limits and directory features. The target factory registers concrete backends that it can instantiate. A new radio driver supplies the adapter, identity and capability declarations and the platform binding. A new persistent wire format still requires an explicit codec, migration and compatibility test.

For a service with its own addresses, add its adapter to the target's `CommunicationPlan`. It contributes conversation actions, a bounded inbox and optionally a map layer. The page borrows routes from a single owner. The dashboard and recent list enumerate the same independent providers. Duplicate or mismatched owners reject the assembled bindings before use. No plugin can enable a missing hardware capability by returning a menu item.

`test_communication_workflows.cpp` installs an additional network with the same visible peer number as the selected mesh. It exercises its own identity, discovery, channel and group availability, message submission, receipt correlation, position, short voice, badge, preview and overlay lifetime. It also attempts to reuse a stale peer and to register a duplicate owner. This is an adapter contract test. It does not implement an additional wire protocol or add a dependency on Weavefield.

## Reproduce the audit

From the repository root, run the following commands.

```sh
python3 tools/architecture/check_communication_workflows.py
python3 tools/architecture/check_communication_workflows.py --inventory > communication-sites.tsv
python3 scripts/check_esp_stack_hygiene.py
python3 tests/reticulum_conformance/check_scope_guard.py
cd builds/linux_cmake
cmake --preset linux-simulator-debug
cmake --build --preset linux-simulator-debug-build
ctest --preset linux-simulator-debug-test
```

The TSV lists matching definitions and calls by category, relative path, line and operation. It is a review aid. Use the build matrix to distinguish selected drivers, optional features and test-only code. Template instantiation, queued events and persistence recovery also require behavioral tests. The standalone host suites under `tests/` cover these boundaries with production stores, isolated services and filesystem doubles.
