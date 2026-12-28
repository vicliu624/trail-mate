# Team chat presentation

`TeamRichPayloadProjector` decodes stored Team chat entries. It produces a body, optional labels, and one shared message kind. The sender, team identity, direction, timestamp and record identity come from the log and the current team snapshot.

## Projection contract

```text
TeamChatLogEntry -> TeamRichPayloadDisplay
```

| Stored content | Shared kind | Display |
| --- | --- | --- |
| Text | `MessageKind::Text` | Message body |
| Location or marker | `MessageKind::SharedLocation` | Coordinates and optional label, with a Location or Marker badge |
| Command | `MessageKind::Command` | Command name, optional coordinates and note, with a Command badge |
| Unknown type, unknown command or malformed structured message | `MessageKind::Unsupported` | Readable, non-actionable placeholder |

A shared marker is a designated point. Displaying it does not update a participant's current position. The Team log retains the original bytes, including altitude, marker identifier, command radius and priority. A display summary cannot be used to reconstruct a command.

`TeamChatPresentationSource` copies the projected kind to `ref.kind`. This is the only discriminator for message semantics. It copies the summary to `MessageRow::text`, the badge to `MessageRow::content_badge`, and the title to `MessageRow::content_title`. The conversation preview uses the same summary. A placeholder keeps the surrounding history readable and cannot be retried.

## Rendering

The color renderer displays the body and any structured labels. Watch uses a compact badge prefix. Mono displays the same body. Each renderer works with generic row fields. A missing badge or title affects only the presentation. Resetting a row clears the labels so a later text message cannot inherit them.

`ChatUiController` selects conversations and forwards user actions. The Team runtime owns sending and encoding. Only the Team projector decodes stored locations and commands for display. The shared row and renderers have no dependency on the Team codec, log entries, or command types.

## Resource bounds

The projector writes directly into fixed buffers. The body holds up to 159 bytes of UTF-8 plus a terminator. When a valid text payload exceeds the limit, the projector reserves three bytes for an ellipsis and cuts at a code point boundary. Legacy Team decode helpers may return strings. The projector does not allocate additional strings for formatting.

The Team log API returns a vector of recent entries. The source requests at most the workspace message capacity for a conversation. The projection neither mutates the log nor changes its schema or the radio packet format.
