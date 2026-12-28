# Contact identity, discovery and addressing

A person reading a contact card needs four independent answers.

1. Which peer did I select?
2. How did the application learn about it?
3. What have I decided about that peer?
4. Which actions are possible with the current address and permissions?

The business values live in [peer.h](../../modules/core_communication/include/communication/peer.h) and [discovery.h](../../modules/core_communication/include/communication/discovery.h). Each adapter remains responsible for its native records, transport commands and persistence. The application can show a contact or read a conversation even when it cannot send.

## Evidence from the existing products

| Source | Identity used by the workflow | Discovery and trust | Message destination |
| --- | --- | --- | --- |
| Meshtastic | Node ID scoped to the Meshtastic directory | Passive NodeInfo, directed request, broadcast query or identity announcement when supported. Verification binds the current public key. | A unique node on a valid channel. |
| MeshCore | Full 32-byte public key. A numeric observation can be provisional. | Observation, directed request, neighbor scan, local or flooded advertisement. Only an explicit confirmation grants verified status. | A unique current route to the selected key. A number shared by two keys is ambiguous. |
| Reticulum | All 16 destination bytes, including a zero low word. RNode belongs to this same namespace. | Announcements and imported destinations. Local trust has its own meaning. | The complete destination. The presentation number alone is insufficient. |
| APRS | Canonical callsign and SSID. An object, bulletin group or Bluetooth device is a different entity. | Received station activity and local address book entries. Saving a station grants no verification. | An individual station. Changing our own SSID does not rename the other station. |
| Team | Eight-byte team ID and the member number within that team | Current roster. Pending and removed membership cannot authorize an action. | The team conversation. A readable roster does not guarantee a team key or a private route. |

## Selection and dispatch

- Project a native record to a transient `Peer`. Keep the native lookup key with the selection. List order, labels, signal, route and channel do not identify the peer.
- Compute save, rename, remove, ignore, verify, details and message independently. An ignored favorite retains its saved relationship. Unignoring it restores the saved listing.
- At dispatch, look up the selection again. Reject a missing or changed identity and recheck the required capability and delivery scope. Only the adapter converts the current result into a destination. A queued operation must retain its original subject across a protocol change or rebind.
- For manual key verification, bind the subject and credential when the challenge starts. Compare both at confirmation and again at the directory write. A new observation cannot grant user trust. Keep a failed commit from exposing a verified record.
- Discovery capabilities distinguish observing, asking a particular peer, broadcasting identity, scanning, and advertising locally or by flood. A scan may transmit. Recheck the active adapter, transmit policy, readiness and any required target before admission. A locally accepted request does not establish radio delivery.
- Treat historical conversation lookup separately from permission to send. Legacy MeshCore rows that contain only a number and a channel cannot establish the historical owner's full key. Do not guess a past owner or transfer trust from those rows.

## Adding a source

Choose a distinct business owner and a lossless key within its scope. Use up to 32 bytes, reject unrepresentable values and keep temporary identities distinct from stable ones. Implement the native projection, current lookup, supported intents and action handlers. Register the adapter at composition. A new mesh transport also needs an explicit owner in the mesh protocol traits.

The reusable selection contract accepts a lookup callable. It requires no second address book, global registry, base class or per-peer heap allocation. The key and peer have compile-time size limits of 36 and 56 bytes. The compact mesh browse entry is limited to 52 bytes. A hydrated mesh row also carries a 32-byte key field. Protocol-specific screens such as destination import and call diagnostics remain separate.

[Workflow tests](../../modules/ui_presentation/tests/test_peer_workflows.cpp) include a synthetic source whose realm and endpoint identify the peer. Reordering the source, revoking its permissions and returning a replacement record exercise the same selection rules. [Discovery tests](../../tests/peer_discovery/test_discovery.cpp) cover admission and policy. [Directory tests](../../modules/core_chat/tests/test_mesh_peer_directory_contract.cpp) cover collisions and trust changes. The synthetic case demonstrates the business contract only. A new transport still needs its actual codec, runtime wiring and integration tests.
