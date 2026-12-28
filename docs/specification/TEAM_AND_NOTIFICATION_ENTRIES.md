# Team messages and notification entry points

Use this checklist when adding a receiver, a chat page or a notification presenter. A notification is evidence that an arrival was accepted. Dismissing it has no effect on unread state. A page can acknowledge a message only after displaying it.

## Team history and unread state

| Check | Production owner | Required behavior |
| --- | --- | --- |
| Receive | `TeamService` → platform Team event sink → `team_page_handle_event` → `TeamPageActivitySink::consumeChat` | Validate membership and all eight Team ID bytes. Distinguish a remote sender from a local echo. |
| Commit | `TeamPageActivityStoreAdapter` and `TeamPageStateStore::save` | Append structured history and commit the unread snapshot before publishing an arrival. Report a failed write. A failed commit must never trigger a second radio send. |
| Present | `TeamChatPresentationSource` | Use the stored row identifier in `MessageRef.local_id`. Page backwards from the newest entry. Preserve the latest conversation preview while showing earlier messages. |
| Read | `ChatWorkspaceModel::markVisibleRead` → `TeamChatActionSink::markReadThrough` → `TeamChatCommandRuntime` | Require the current Team and a visible inbound row on the latest page. An outgoing tail, a draft, a list preview and an older page cannot advance the boundary. |
| Reconcile | `ITeamUiChatLogStore::countIncomingAfter` and `ITeamUiSnapshotStore::commitChatRead` | Confirm that the boundary exists in this Team and count later inbound rows. Recheck membership and the live counter before updating. A stale read cannot raise unread or clear later arrivals. |
| Refresh | `TeamPageStateStore::loadOnce` | Consume the committed remaining count before handling the next Team event. A failed read leaves the previous counter and generation intact. |

The history and membership snapshot are separate stores. The application assigns each new inbound row a per-Team ordinal. The snapshot records the last ordinal already included in the unread count. If the history write succeeds but snapshot publication fails, loading the active Team adds only the missing suffix. A successful read saves the recovered ordinal together with the remaining count. Restoration never replays an alert.

The replay window covers up to eight recent inbound rows retained in the active log. A match requires the same Team, sender, security round, nonzero wire ID, sender timestamp when supplied, payload type and exact payload. A missing wire ID gives insufficient evidence to merge two arrivals. Local receive times do not distinguish retransmissions. A sender restart with a reused ID and identical content in the same round and sender clock tick cannot be distinguished from a replay.

Linux SQLite uses the existing autoincrement sequence scoped to the Team. An evicted row cannot authorize a read. The memory provider uses a local counter. Neither provider derives identity from timestamps, payloads or positions in the current page.

The ESP SD provider reads CH v1 and v2 and extends new inbound records with an eight-byte CH v3 suffix in the header. Rotation preserves the latest ordinal even when an outbound row starts the new segment. A visible row uses its file offset qualified by a process-local log generation. Changing the Team, replacing the medium, rotating the file or recreating it through the provider invalidates old visible-row tokens. A cold header pass restores the last ordinal and the recent replay offsets. The log reader uses a 512-byte window and holds offsets for the requested page.

New SD directories use all 13 base32 digits of the Team ID. A pre-existing full directory takes precedence. The old abbreviated directory can be reused only if its snapshot or key record identifies the same Team and the available ownership records agree. Unattributable files remain untouched. History reads must never change `/team/current.txt`.

## Arrival and presentation owners

| Target | Entry | Alert and navigation policy |
| --- | --- | --- |
| Shared mesh text | `ChatService::commitIncoming` | Only a newly inserted row reaches committed-message observers. Duplicate, deferred and failed writes cannot present an arrival. A deferred commit retains its originating protocol. |
| Linux mesh | `LinuxChatEventBusBridge` → `IncomingNoticeSink::deliver` | The event bus invalidates timelines. The notice sink owns alerts and excludes the Team channel. Direct MeshCore navigation needs a captured unique full peer key. Reticulum navigation needs the complete destination. |
| Linux Team | `ShellSession` → `bindTeamChatArrival` | Present committed remote text when the Team conversation is not already visible. Preserve the entire Team ID and revalidate it on entry. |
| Linux APRS | `aprs::Service` → `LinuxAprsRuntime` → `AprsNotificationQueue` | Notify only on live, successful journal insertion. Respect the station, SSID, mute settings and category masks. `IncomingNotice::fromRadio` maps a complete conversation before queueing the preview. Reports are informational. |
| Linux voice | `LinuxAppServices::dispatchPendingEvents` | Resolve the inbound attachment in its inbox. Reject read, outgoing and ignored items. Incomplete private identities cannot authorize a jump. |
| Linux presentation | `IncomingNoticeSink::deliver` → shell preview or desktop fallback | Use one visual presenter. The shell validates the displayed ticket and opens through `openRecent`. A replaced ticket must never open the replacement. |
| ESP Arduino mesh and voice | `ChatEventBusBridge` or `publishIncomingVoiceMessage` → `handleUiEvent` | Respect message alerts and vibration preferences. The transient preview does not mark a conversation read or authorize navigation. Voice events carry an attachment ID. |
| ESP Arduino Team | `handleUiEvent` → Team shell → committed arrival callback | Present text, location and command alerts only after the Team commit. Apply the existing alert switch once. The raw Team event is dispatch input only. |
| ESP HostLink Team | `handleUiEvent` → `hostlink::bridge::on_team_state_changed` | Only products with USB HostLink enabled refresh a ready link after handling Team events. A chat arrival requires a committed receipt. Cache the payload fingerprint only after a successful enqueue. |
| ESP HostLink receive | `hostlink_bridge_radio.cpp` → `on_event` | The legacy text event carries no protocol selector. Check the active protocol against the committed source and verify the stored row before exporting. Reject stale IDs, unscoped events, attachments, numeric-only MeshCore direct hints and incomplete Reticulum destinations. |
| ESP-IDF mesh | `IdfAppFacadeRuntime` → `ChatEventBusBridge` → `dispatchPendingEvents` | The producer uses a zero-wait queue operation. Only the display-locked dispatcher presents a committed text preview, then the regular chat event pump refreshes the timeline. A full queue coalesces one refresh request without repeating the alert. |
| ESP-IDF Team | `dispatchTeamUiEvent` → Team shell → commit receipt | Require a successful inbound commit. Use the same foreground check and alert settings as IDF mesh. An active draft, an older page, a different Team or an overlay does not count as reading the arrival. |
| Nordic monochrome | `ui::mono::Runtime::onCommittedMessage` | Take protocol and identity from the committed row. Take radio diagnostics from its original frame. Gate the sound and light independently. |

## Regression checks

Run the standalone CMake suites in `tests/linux_team_chat_history`, `tests/team_position_store` and `tests/esp_chat_store`. The Team page state test in `modules/ui_shared/tests/test_team_page_state_store.cpp` exercises delayed page writes. The host SD tests link the production ESP provider against a filesystem double.

The IDF queue test runs the production chat service, history, observer and event bus with a one-slot FreeRTOS queue double. It checks deferred storage, protocol changes, duplicate arrivals, nonblocking overflow, refresh coalescing and observer teardown. The reading predicate tests cover a foreground timeline, background, loading, older messages, overlays, a list, a draft and another Team with the same low ID.

Exercise two identical messages from one sender in one second. Present the first, insert the second, then acknowledge the displayed page. One message must remain unread after reopen. Repeat with an outgoing tail, a different Team sharing the abbreviated directory name, a stale page, a failed snapshot publication and a rotated log. None of these checks requires radio transmission.
