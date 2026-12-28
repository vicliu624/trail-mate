# Chat Workspace Model Specification

## Purpose

`ChatWorkspaceModel` is a presentation-layer ViewModel.

The workspace keeps the following presentation state.

- selected conversation
- conversation list offset
- message list offset
- pending submission and read tickets used to match asynchronous results

It does not own:

- ChatService
- ContactService
- TeamService
- MeshSession
- message repository
- pending queue
- ACK tracker
- retry state
- failure inference
- read/unread ledger

## Pattern

This model follows:

- MVVM / Passive View
- Source/Sink Port
- Immutable Snapshot
- CQRS Read/Command split

## Snapshot Flow

Renderer calls:

```text
ChatWorkspaceModel::snapshot()
    -> IChatPresentationSource::buildChatWorkspaceSnapshot(request, out)
```

The returned `ChatWorkspaceSnapshot` is an immutable value object for UI
rendering.

## Action Flow

Renderer calls:

```text
ChatWorkspaceModel::open(request)
ChatWorkspaceModel::sendMessage(text)
ChatWorkspaceModel::markVisibleRead(displayed_page)
```

The model forwards actions to `IChatActionSink`.

## Read State Authority

`ChatWorkspaceModel::markVisibleRead(displayed_page)` requests a read commit
after the renderer displays the latest page. The selected conversation,
each row's owner and the current page must agree. The last visible incoming
row supplies a stable local sequence. An outgoing-only page has no read
effect. A missing sequence, historical page or stale selection cannot clear
the conversation.

The authoritative read/unread owner is `ReadStateLedger`, as frozen by
`RUNTIME_OWNERSHIP_BOUNDARY_FREEZE.md`.

Required flow:

```text
Renderer
    -> ChatWorkspaceModel::markVisibleRead(displayed_page)
    -> IChatActionSink::markReadThrough(id, last_incoming, ticket)
    -> app/runtime read command
    -> ReadStateLedger commit or pending result
    -> ConversationProjectionStore / ChatPresentationSource
    -> unread badge projection
```

The workspace tracks an asynchronous ticket until the matching provider
reports the result. Concurrent arrivals after the cutoff remain unread.
Conversation index entries, SD file
headers, unread counters, and app badges are projections of the ledger. They
may cache or mirror read state, but they must be rebuildable from
`MessageLedger + ReadStateLedger`.

Renderers must not hide an unread badge as the source of truth. They may only
show the projection returned by `IChatPresentationSource`, or a clearly pending
state produced by the read command path.

Mark-read failure semantics must stay explicit:

- committed: projection may clear the unread badge.
- pending: projection may show a temporary pending read state.
- failed: projection must not pretend the conversation is read.

The same rule applies to Mesh, Team and APRS. Use the complete owner, including
the Team ID or station pair where applicable. Compact clients without a
workspace use [the same visible-record contract](CHAT_CLIENT_ENTRY_POINTS.md)
through `chat::read::acknowledgeVisible`.

## Protocol Send Eligibility

Conversation protocol and active send protocol are separate facts.

`ConversationId.protocol` identifies what protocol produced or owns the
conversation. The active runtime protocol identifies which transport can send
right now. If they differ, the conversation remains visible and selectable, but
it is read-only for chat commands.

Required behavior:

- Read paths must continue to show cross-protocol conversations and messages.
- Compose, reply, retry, and `sendMessage` must be disabled or rejected for
  cross-protocol conversations.
- `IChatActionSink` adapters must map `SendMessageView.conversation` back to a
  full core `chat::ConversationId`; they must not drop the protocol and send by
  bare `channel + peer`.
- Devices that lack a channel creation entry may add one in their renderer, but
  renderers that already provide channel selection must not grow a second
  duplicate entry.

## Selection and recipient binding

`selectConversation(id)` delegates to `open({id})` for history. A request
from a directory can also bind a selected full credential.

Semantics:

1. Validate the presentation `ConversationId`.
2. Resolve the provider and verify the current owner and any supplied peer key.
3. Check compose eligibility when opening a draft.
4. Ask `IChatActionSink::selectConversation(id)` to accept the target.
5. On acceptance, select the conversation and reset `message_offset`. A failed
   request preserves the previous selection and pending submission. Opening
   the conversation alone never advances unread state.

## Message Paging

`ChatWorkspaceRequest::message_offset` counts records skipped from the newest
end. Zero selects the latest window. Older pages increase the offset and newer
pages decrease it. A renderer uses `has_older_messages` and
`has_newer_messages` from the current snapshot to choose available actions.
Rows within a page run from oldest to newest.

## Send Feedback

`ChatWorkspaceModel::sendMessage(...)` submits a command and returns only local
command acceptance/rejection.

It must not:

- wait for ACK
- infer final send success
- show send success/failure feedback
- depend on the active page after the command is accepted

Final outgoing send feedback is produced from runtime delivery result events as
specified by `CHAT_DELIVERY_FEEDBACK_SPEC.md`.

## Source/Sink Adapter Contract

`ChatPresentationSource` is the product chat read projection adapter. It may
read `ChatService` and `ContactService`, and may use
`chat_presentation_adapters` to map core chat types into `ui_presentation`
rows.

It must not:

- send messages
- mark conversations read
- mutate `ChatService`
- access LVGL widgets
- access radio, mesh adapters, PKI, or packet builders

`RuntimeChatActionSink` is the runtime command adapter. It may
translate UI actions into `ChatService` commands.

It must not:

- build `ChatWorkspaceSnapshot`
- format UI labels
- access LVGL widgets
- inspect renderer state
- build radio packets or perform PKI logic

## Pending / Failure

`ChatWorkspaceModel` must not own pending messages, ACK tracking, retry state,
or failure inference.

Pending/failure projection must flow through:

```text
ChatService / MeshSession / ACK tracker / pending store
    -> IChatPresentationSource
        -> MessageRow.delivery
        -> MessageRow.failure
```

Until structured failure ownership is explicit, the compatibility projection is
limited to the coarse `chat::MessageStatus` available from `ChatMessage`.

## Team Chat

Team chat is not part of the generic DirectPeer/Channel path.

Team rows use:

```text
ConversationKind::Team
```

Team send/read/projection semantics are handled by a dedicated Team Chat
Presentation phase.

## Contract Role

This file is an Architecture Decision Record and ViewModel contract. It
constrains later implementation; it is not only descriptive documentation.
