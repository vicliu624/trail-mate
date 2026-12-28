# Communication workflows

A contact, a location, a preview and a history row can refer to the same
conversation. All four entry points must preserve the identity the user
selected. The transport owns encoding, credentials and delivery. The view
owns focus, rendering and user gestures.

## Entering a conversation

[ConversationRequest](../../modules/core_communication/include/communication/conversation.h)
contains a conversation ID, an intent and an optional captured peer key.
It is a bounded value with no pointers into directories, receive buffers or
widgets. History may be readable when composing is forbidden. Opening a draft
does not read the timeline.

1. A source adapter converts its selection to a complete request. A contact
   supplies the original peer key. The same short number or screen row may
   name a different station after a refresh.
2. On the shared color UI, `openChat` sends the request to an existing
   workspace or keeps one request until Chat enters. Failed launch clears the
   pending value. The compact Mono page consumes its own request once.
3. [ChatWorkspaceModel](../../modules/ui_presentation/src/chat/chat_workspace_model.cpp)
   checks the current owner and asks its action sink to bind any captured
   peer. The default implementation declines a binding. Direct entry to an
   editor additionally requires compose permission. External navigation may
   not destroy a draft or interrupt key verification.
4. Selection changes only after admission. A visible latest page may
   acknowledge its displayed records. A menu, preview, list, older page or
   rejected request never acknowledges content. Timed-out or late results
   remain scoped to the original provider and request.
5. Revalidate the recipient on send, retry and media actions. A local queue
   admission and a transport acknowledgement are separate outcomes.

## How the domains cooperate

| Trigger | Business result | Conditions |
| --- | --- | --- |
| Contact selected | Open a draft or readable history | [Native identity and relationship](PEER_WORKFLOW_SPEC.md), still bound to the same directory and key |
| Position report | Update an observation | No chat read or unread change. A map pick preserves its reporting station. |
| Team member shares position | Submit a report and record its accepted local position | Current team, current security round, transmit permission and fresh measurement |
| Team member selects a meeting point | Submit a chat marker | A designated location remains a marker even when GPS provided its coordinates. |
| Stored voice clip | Merge a typed attachment into the proper timeline | A qualified scope and local ID identify playback. Only rendered incoming IDs can be marked read. |
| Incoming notification | Request the original conversation | A current one-shot ticket, an exact target and a successful open. A report does not become a direct message. |
| Team text | Persist history and commit the unread snapshot before publishing | A storage failure is reported. The workspace owns the later read commit. |

The [voice projection](../../modules/core_communication/include/communication/voice.h)
holds metadata only. The embedded reader uses the bounded visible set
synchronously. The Linux worker copies the IDs for asynchronous processing.
Each original clip stays in its existing media store. Legacy private metadata
does not recover a missing Reticulum destination or the original MeshCore key.
Unresolved targets cannot authorize a notification jump.

The Linux shell keeps one preview. Its action token is invalidated on replacement
and consumed before navigation. A pointer press on an old preview cannot select
its replacement. Enter can activate a preview outside text entry, while dismissal
and ordinary input retain their own behavior. Team history and the unread snapshot
are separate persistence operations. A failed metadata save cannot roll back an
already durable history entry.

## Directory actions and channel admission

The [section model](../../modules/ui_presentation/include/ui_presentation/contacts/directory.h)
describes which sections can be used. The contact menu binds focus, selection
and visibility to the same ordered controls. A change of provider rechecks the
selected section and falls back to Contacts when necessary. A group, a channel
and a discovery command can be displayed without inventing a peer.

The [channel policy](../../modules/core_chat/include/chat/usecase/channel_policy.h)
separates visible slots, writable channels and historical identities.

| Existing source | Channel behavior | Failure behavior |
| --- | --- | --- |
| Meshtastic | Slots 0 and 1 represent the primary and secondary channels. Slots 2 through 7 remain visible for compatibility. | Reserved slots never alias the primary channel. A secondary broadcast requires its own configured key. |
| MeshCore | Slots 0 through 7 keep their original numbers. An enabled slot 0 can use the public default. | A disabled channel or a missing required group key blocks channel messages. Private messages retain their own credential checks. |
| Reticulum | The full destination identifies the recipient. The transport sends using the primary slot. | Earlier secondary-slot history remains readable. A missing destination cannot be promoted to a broadcast. |

The color UI consults the current owner, capability and channel policy when
offering a draft and submitting it. Mono and uConsole consult the same
channel policy. A successful check never promises radio delivery.

The [peer command use case](../../modules/core_chat/include/chat/usecase/peer_commands.h)
revalidates the full destination on activation. A contact action requires its
original directory record. History can still request a path to a valid
destination that has not been saved. A configured group or ignored recipient
does not offer personal Ping or Call. The adapter exposes these operations
independently. Call is only offered from Contacts.

An interactive group edit binds the original destination and excludes the
address field from keyboard and touch editing. Creating a duplicate, editing
a different address and removing a missing target fail before publication.
The existing journal remains responsible for the metadata and credential
transaction. The non-interactive upsert interface is retained.

## Extension and verification

Supply a scoped owner and native identity mapping. Implement the existing
presentation and action ports, including recipient binding for contact entry.
Register the source, available actions and optional updates in the target's
composition. Register any inbox projection and conversion from native arrivals
at that same application boundary. A protocol with no private voice route or
location sharing should leave those capabilities absent. New on-air formats,
storage and specialized settings remain the responsibility of their adapters.

- [Provider workflow](../../modules/ui_presentation/tests/test_communication_workflows.cpp)
  exercises an extra owner, permission changes, message kinds and expired
  subjects using the same workspace.
- [Notification targets](../../apps/linux_cardputer_zero/tests/linux_incoming_notice_routes_test.cpp)
  covers stale tickets, full credentials, group addresses and local SSIDs.
- [Contact entry](../../apps/linux_cardputer_zero/tests/linux_contacts_team_visibility_test.cpp)
  checks a guarded draft, distinct slots, changing team membership and a
  read-only team.
- [Private radio UI](../../tests/bluez_aprs_integration/run_ui_test.py)
  exercises the launcher preview with `--live-chat list`, an already open
  thread with `--live-chat thread`, and a keyboard map pick followed by the
  Message action with `--chat-from-marker`. These tests use a private D-Bus
  peer and a receive-only configuration.
