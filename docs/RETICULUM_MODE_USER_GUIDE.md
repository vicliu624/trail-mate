# Reticulum Mode User Guide

This document describes the user-facing behavior of Trail Mate when the active
protocol is `Reticulum`. It focuses on the parts that a field user needs to
configure, especially shared group destinations and their shared keys.

## Current Product Model

Trail Mate treats `Reticulum` as a product protocol at the same level as
`Meshtastic` and `MeshCore`.

Reticulum mode can use more than one carrier interface at the same time:

- LoRa through the device's RNode-compatible raw LoRa carrier.
- Wi-Fi through a Reticulum TCP gateway using the upstream TCPInterface HDLC
  framing on port `4242` by default.

The Wi-Fi carrier is not MQTT, HTTP, or a separate Trail Mate protocol. It is
just another Reticulum interface under the same Reticulum runtime. Contacts,
Nearby, Groups, announces, path requests, proofs, links, and LXMF packets all
flow through the same Reticulum product layer, then fan out through the enabled
carrier interfaces.

By default, LoRa is enabled and the Wi-Fi gateway is disabled. To use Wi-Fi as
an additional Reticulum carrier, configure normal Wi-Fi credentials first, then
open Settings > Network while the active protocol is `Reticulum` and set:

- `Reticulum LoRa`: keep enabled when LoRa should remain active.
- `Wi-Fi Gateway`: enable the TCP gateway carrier.
- `Gateway Host`: the hostname or IP address of a Reticulum TCP server or
  backbone node.
- `TCP Entry`: choose one of the three TCP slots before editing its host or
  port. Fresh configurations use `sydney.reticulum.au`, `node.reticulumnet.nl`
  and `rmap.world`, all on port 4242. Existing custom configurations are kept.
  Clear a host to remove an entry; later entries shift forward. Changes are
  saved through the device's TMS configuration flow. See
  [network configuration](reticulum_network_config.md) for selection evidence
  and board-specific limits.
- `Gateway Port`: usually `4242`.
- `Auto Wi-Fi`: when enabled, Reticulum will ask the Wi-Fi runtime to connect
  before opening the gateway socket.

Trail Mate prevents disabling both Reticulum LoRa and Reticulum Wi-Fi gateway
from the device UI, because that would leave Reticulum selected with no carrier
interface.

## Wi-Fi Gateway Operating Model

Trail Mate uses the Reticulum Wi-Fi gateway as a low-frequency terminal ingest
path. The default role is a terminal endpoint. Optional propagation custody is
explicitly enabled and has the storage and capacity limits described below.

In practical terms, the device prioritizes:

- direct and group LXMF chat
- proofs and link/resource traffic needed for local conversations
- Trail Mate appdata such as team position and realtime track messages
- enough announce/path discovery to keep Nearby, Network, and the SD-backed
  address book useful

Public Wi-Fi Reticulum traffic can be much noisier than a handheld device should
process at full rate. Trail Mate therefore samples public discovery, summarizes
background RX logs, keeps the Network view bounded to the newest announce
entries, and avoids turning unrelated Wi-Fi path/announce traffic into LoRa
transmissions or high-frequency SD writes.

While the screen is awake, Reticulum Wi-Fi background work is intentionally
minimal. The device keeps direct/group chat, active local link traffic,
path responses for messages you send, and local Trail Mate business traffic
working; public announce discovery and non-urgent storage are deferred until the
screen is sleeping.

This is expected behavior. Seeing only a partial or slightly stale public
announce view is preferable to making chat, the keypad UI, LoRa, or SD storage
unreliable.

## Supported Reticulum Boundaries

Trail Mate is a Reticulum endpoint with bounded chat, call and page features.
The presence of shared protocol helpers does not expand the device's supported
roles or resource limits.

| Area | Supported boundary |
| --- | --- |
| Public routing | Terminal discovery and local conversations; public announce rebroadcast and a general transport/router role are not provided. |
| ESP resource reception | Bounded small, single-segment resources. Large transfers, split assembly and resource metadata are rejected; ESP does not stream large incoming resources to storage. |
| Linux resource reception | Single-segment resources within the current 3 MiB ceiling. The actual advertisement entry rejects split resources and metadata; a shared assembly helper does not establish product support. |
| Nomad pages | The page-only, cache-first Micron subset and rendering limits described below, including bounded interactive forms when a page request handler is available. File downloads, attachments and recursive partial execution are outside this browser. |
| Protected interfaces | IFAC on manually configured TCP interfaces through the SD configuration. RNode/LoRa and AutoInterface IFAC are pending. |
| Propagation role | Message submission and retrieval as a client. Optional `service_enabled` (default false) enables bounded storage-backed custody and recipient-scoped retrieval. Custody acknowledgment requires verified persistent storage. Complete public transport routing, shared-instance service and general propagation-node peering are outside this role. |
| Peer calls | The documented Sideband-compatible LXST profile over an eligible Wi-Fi gateway; other call profiles are not implied. |

These boundaries also apply when the Wi-Fi carrier reaches a public transport.
Connecting to that transport does not turn the terminal into a public service.

## Reticulum Calls

On Pager-class hardware with a microphone, speaker, ES8311 audio codec, and
Wi-Fi gateway connectivity, Reticulum mode supports Sideband-compatible LXST
telephony links on `lxst.telephony`.

Calls are Wi-Fi-gateway only. Trail Mate does not place call audio on LoRa,
because the LoRa channel is too slow and too precious for realtime voice. The
Contacts action menu shows `Call` for Reticulum peers when the peer has a known
LXMF/Reticulum identity and the active adapter reports call support.

During a call, Trail Mate enters Reticulum call realtime mode:

- LXST call audio, LinkIdentify, signalling, and hangup packets keep running through the
  Reticulum Wi-Fi gateway
- Codec2 and the ES8311 audio path run at the call's realtime cadence
- MQTT, GPS collection, HTTP/downloads, OTA,
  pack/language/image fetches, public discovery, periodic announces, LoRa
  polling, and non-urgent SD writes are paused or deferred

Incoming calls wake the device into the Call Page even if the screen was
sleeping. The page lets you answer, decline, adjust speaker volume, or hang up.
The interruption navigator restores the previous page after call cleanup.

## Reticulum Identity

To reuse an existing RNS identity, connect the device to the browser device
management page and open **Restore device identity**. Choose **Reticulum
private-key file**, select the original 64-byte binary file written by RNS
`Identity.to_file()`, and review its identity hash and LXMF delivery address.
Confirm the replacement only after comparing these public addresses. The page
processes the private key locally and uses the existing device-author restore
operation; the device must advertise seed-format restoration support and be idle.
After the acknowledged restart, reconnect and select **Verify after reconnect**.
A lost write response is an uncertain result: verify before trying again.
Importing the same private identity preserves its identity and delivery addresses
for existing peers; it does not transfer contact lists or message history.
Existing stored messages, contacts and configuration are not erased by identity
restoration. The encrypted Trail Mate backup option remains available separately.

When the active protocol is `Reticulum`, Settings > Network shows the local
Reticulum identity facts that are useful when exchanging addresses with another
person:

- `Identity Hash`: the local Reticulum identity hash.
- `LXMF Address`: the local LXMF delivery destination hash. Share this when
  someone needs to address this Trail Mate directly over LXMF.

The 16-byte Reticulum hashes are shown as 32 hexadecimal characters. On small
screens Trail Mate wraps them after 16 characters; the line break is only a
display wrap, not part of the address.

The read-only `Announcements` row reports whether local announcements are ready
or waiting for time, storage, or history repair. A previously used or imported
identity needs reliable announcement history or a newly observed time source
before it can start a missing history. A plausible date restored from an RTC
alone cannot establish that history. Set time through the device's time controls,
use a fresh GNSS fix, or connect a supported network or host time source when
the row reports that it is waiting for time. A successful time observation wakes
pending announcements without using a carrier retry. Storage or history errors
remain visible and prevent an announcement from claiming an unrecorded time.

When the active protocol is `Reticulum`, the main menu also shows a `Network`
app with the Nomad-style network icon. That app is the Reticulum network view,
not the source of truth for local identity addresses.

Current boundary: the `Network` app renders Reticulum status, the latest
SD-backed announce directory entries, and a small Nomad/Micron page browser.
It shows at most the newest 100 announces so the UI stays responsive on the
device. Use the search shortcut (`/` or `s`) or the search button to filter by
announce display name, destination hash, identity hash, or announce aspect.

The browser address bar accepts a Reticulum destination hash followed by a
Nomad page path such as `<destination>:/page/index.mu`. Hyperlinks in cached
Micron pages are navigable, and relative links such as `/page/about.mu` resolve
against the current destination. Page bodies are loaded from the SD cache under
`/trailmate/reticulum/pages/<destination>/...`; if a page is not cached yet,
the browser first shows an explicit cache-miss/loading state instead of falling
back to the node summary. On ESP Reticulum builds, a cache miss can start a
bounded, best-effort Nomad page request through the Reticulum runtime; the page
is rendered only after the response is saved back into the same SD cache. If
the runtime is not ready, the request times out, or the build has no request
handler, the browser keeps the failure state visible.

Trail Mate intentionally supports a bounded Micron page and form subset here, not a
complete NomadNet desktop browser. The table below compares the upstream
NomadNet Micron surface with Trail Mate's device browser boundary.

| Upstream Micron area | Upstream syntax / behavior | Trail Mate today | Boundary decision |
| --- | --- | --- | --- |
| Page color headers | `#!fg=<color>` and `#!bg=<color>` before the first non-header line | Supported | Keep |
| Color values | `RGB`, `RRGGBB`, and grayscale-style values used by the parser | Supported as `RGB`, `RRGGBB`, and `gNN` | Keep |
| Comments | Lines beginning with `#` | Supported after page color headers are parsed | Keep |
| Blank lines | Empty line | Supported as a small spacer | Keep |
| Literal blocks | A line containing only `` `= `` toggles literal mode; <code>\`=</code> inside a literal emits `` `= `` | Supported | Keep |
| Section headings | Leading `>`, `>>`, `>>>`, and deeper levels set section depth and render heading rows; empty headings can create indented blocks | Supported up to eight levels | Keep |
| Section reset | `<` at the start of a line resets section depth | Supported | Keep |
| Dividers | `-` renders a divider; `-x` uses `x` as the divider glyph | Supported for `-` and `-x` | Keep |
| Tables | `` `t ``, optionally with alignment `l`/`c`/`r` and max width, buffers following Markdown-style rows and renders a formatted table | Partially supported: toggles table mode, parses opening-tag alignment/max-width intent, splits Markdown-style rows into up to six cells, treats the first data row as a visual header, and honors separator-row left/center/right alignment; no desktop-grade table layout | Keep the bounded cell renderer; do not add full table layout unless a real device use case appears |
| Bold | `` `! `` toggles bold | Supported | Keep |
| Underline | `` `_ `` toggles underline | Supported | Keep |
| Italic | `` `* `` toggles italics | Parsed, but no separate italic font rendering | Keep as muted visual support |
| Foreground color | `` `Fabc `` and `` `FTaabbcc `` | Supported | Keep |
| Background color | `` `Babc `` and `` `BTaabbcc `` | Supported | Keep |
| Color reset | `` `f `` and `` `b `` reset foreground/background | Supported | Keep |
| Alignment | `` `l ``, `` `c ``, `` `r ``, and `` `a `` set left, center, right, or default alignment | Supported | Keep |
| Inline reset | Two consecutive backticks reset formatting, colors, and alignment | Supported | Keep |
| Escaping | `\x` emits `x` literally inside inline content | Supported | Keep |
| Links | <code>`[target]</code> and <code>`[label`target]</code> | Supported until the page link budget is exhausted, including nested Micron links inside rendered rows; exhausted pages show `link limit reached` | Keep the 32-link budget and explicit degradation |
| Link request fields | <code>`[label`target`fields]</code>, where `fields` can include `*`, field names, or `key=value` request variables | Selected form values are sent as `field_*` entries; constants become `var_*` entries. `anchor=...` remains a navigation hint | Keep the bounded request map and explicit failure status |
| Relative links | Paths such as `/page/name.mu` and same-destination targets such as `:/page/name.mu` | Supported against the current destination hash | Keep |
| Link schemes | `nomadnetwork://...` and `lxmf://...` | Scheme is stripped before navigation | Keep |
| Page resource links | `/file/...`, attachment/resource paths, and non-page remote paths | Rendered as static text with `[resource unsupported]` and counted in the page notice area | Keep page-only navigation |
| Anchors | `` `:name `` declares an anchor; headings get automatic anchors; `#name`, `#`, and external `anchor=...` links can jump within pages | Partially supported: explicit anchors and heading auto-anchors are registered locally; `#name` jumps within the current page; bare `#` jumps to the next heading; `anchor=...` appends `#anchor` to the opened page and scrolls after render | Keep local/static anchor navigation; do not add node-side anchor request semantics |
| Text fields | <code>`&lt;name`data&gt;</code> and <code>`&lt;width&#124;name`data&gt;</code> | Editable single-line LVGL text areas | Share the 12-control page budget |
| Masked fields | <code>`&lt;!&#124;name`data&gt;</code> or <code>`&lt;!width&#124;name`data&gt;</code> | Editable password-style fields | Share the 12-control page budget |
| Checkboxes | <code>`&lt;?&#124;name&#124;value`label&gt;</code>, optional trailing `&#124;*` for prechecked | Interactive local checkboxes; selected values can be submitted | Share the 12-control page budget |
| Radio groups | <code>`&lt;^&#124;name&#124;value`label&gt;</code>, optional trailing `&#124;*` for prechecked | Interactive local radio controls; values with the same name are mutually exclusive | Share the 12-control page budget |
| Form submission | Link request fields submit local field values to node-side pages | Encodes selected values and constants into at most 15 pairs / 256 MessagePack bytes, clears the previous page cache and starts a bounded page request | Requires an available request handler and page storage; refusal remains visible |
| Partials | A line starting with `` `{ `` embeds a partial: `url`, optional refresh seconds, optional submitted fields, optional `pid=` identity | Renders `[unsupported partial: <url>]` when the URL can be extracted, otherwise `[unsupported block]`; partials are counted in the page notice area | Do not implement dynamic partials |
| Unsupported inline blocks | Inline `` `{...} `` style constructs in parser-compatible surfaces | Renders `[unsupported inline]` | Keep as explicit fallback |
| Unknown Micron tags | Any inline Micron tag outside this bounded renderer | Skipped and counted as `unsupported Micron tags: N` at the bottom of the page | Keep as explanatory degradation |
| UTF-8 / glyph output | Upstream expects UTF-8 and recommends Nerd Font glyph support | UTF-8 text is chunked safely; glyph support depends on available LVGL fonts | Keep best-effort |
| Browser/page resources | NomadNet can browse pages, files, dynamic node-side pages, and cached content | Trail Mate renders Micron page bodies from SD cache and can start bounded ESP page requests | Keep page-only, cache-first |

This table is the support ceiling for the device browser unless the product
boundary is explicitly revised. Trail Mate should not silently grow toward full
NomadNet browser behavior just because upstream Micron supports a feature.

The browser does not support scripts, images, attachments,
embedded resources, complex table layout, dynamic partials, large streaming
pages, or unlimited links. The current device budget is intentionally small:
page bodies are rendered from a 4096-byte buffer, each visible page can claim
at most 32 clickable links, 32 local anchors, 180 rendered rows, and 520
renderer-created LVGL objects. Tables render at most six cells per row.
Forms share a 12-control page budget and submit at most 15 values in a
256-byte MessagePack map. Oversized form data shows an explicit limit notice
without starting a request. A missing request handler or unavailable page storage
leaves a visible failure status instead of implying that submission succeeded.
Longer cached page bodies render with a `page truncated` notice; pages that hit
the renderer row/object budget render `Micron page truncated by device render
limit`. Unsupported Micron constructs render an explicit placeholder or notice
so the user can tell the page asked for something this device does not
implement.

## Anonymous Peer

Settings > Network includes `Anonymous Peer` while the active protocol is
`Reticulum`.

When enabled, Trail Mate keeps its local Reticulum identity and can still use
configured destinations, but it does not send local delivery or propagation
announces. It also suppresses local announce responses used for path discovery.
This makes the device less discoverable, but other nodes will not learn the
LXMF Address from normal Reticulum announce traffic. Disable `Anonymous Peer`
when you want ordinary peers to discover and message this device from Reticulum
announces.

In Reticulum mode, the Contacts page uses these filters:

- `Contacts`: saved Reticulum peers or contacts.
- `Nearby`: Reticulum peers learned from announces and path traffic.
- `Groups`: locally configured Reticulum shared group destinations.
- `Ignored`: nodes hidden from the normal contact lists.

For Reticulum peers, the list title follows the same model MeshChat exposes:
the LXMF announce display name first, then a local nickname/remark if no
announce display name is known, then the short hash fallback. Identity hash and
LXMF address are identity/address details, not the primary contact-list name.

`Groups` are not discovered from the Reticulum network. They are explicit local
configuration. Both the destination and its matching shared key must be known
before Trail Mate can send encrypted group packets or decrypt inbound packets.

Contacts also supports the same floating search interaction used by the Network
view. Press `/` or `s` while focus is on the Contacts page to search the current
Contacts, Nearby, Groups, or Ignored list. Meshtastic and MeshCore searches
match node short names; Reticulum searches also match the visible display name,
LXMF destination hash, and identity hash. The search only changes the visible
list; it does not modify the SD-backed node store, contacts, groups, or ignored
state.

Press `f` in Contacts or Chat to hide or show the filter column. This is useful
on the small screen when Reticulum display names are longer than the default
list column can comfortably show.

In Reticulum mode, press `a` in Contacts to add a peer by LXMF Address. The
dialog accepts either a plain 32-character destination hash or the MeshChat-style
`lxmf@...` form; spaces, `:`, `-`, and `_` inside the hash are ignored. Because
this manual entry only contains the delivery destination hash, Trail Mate stores
it as a local contact/node projection first. If the address already exists in
`lxmf_addresses.tsv`, the Add flow synchronously marks that address as a saved
contact so it survives reboot. If the full address is not known yet, a complete
`lxmf_addresses.tsv` row is written only after a real LXMF delivery announce or
path response provides the identity hash and public keys needed for a
verifiable address-book record.

Sending text to an unresolved full address requests its path over the enabled,
ready Reticulum carriers, including LoRa. If the peer is still unknown, the UI
shows `Peer unresolved; retry Send` and keeps the composer and draft open.
Retry Send after a verified delivery announce or path response arrives. The
initial attempt is not queued for automatic transmission. Calls, Nomad pages,
propagation-node traffic and directory operations retain their IP-only policy.

In Chat, press `/` or `s` to search conversation/contact names in the current
Direct, Broadcast, or Team list. The Chat search is a conversation-list filter;
it does not search message body history.

In Reticulum Contacts, selecting a peer opens the action menu. `Chat` opens text
chat, `Info` shows Reticulum identity/address details, and `Call` starts a
Sideband-compatible LXST call when the peer identity and Wi-Fi gateway path are
known. If the device needs a path first, it sends a Reticulum path request and
shows `Path requested`; retry after the peer's announce/path response arrives.

## Group Configuration And Shared Keys

The firmware ships with zero preconfigured Reticulum groups and no default
group key. Up to four groups can be configured. Every member needs the same
full destination hash and the same shared key; the display name is a local label.
A normal peer's LXMF delivery address belongs in single-peer Contacts unless
that endpoint explicitly provides the agreed shared GROUP destination.

Group names, enabled state and destination hashes belong to the application's
normal configuration. On ESP, these records use the SD-first
`/trailmate/config.tms` working configuration and its existing settings mirror.
Linux application snapshots also retain group metadata. Applying mesh settings
uses that active configuration; reopening Contacts does not reload an editable
`groups.tsv` file over saved changes.

Shared keys have separate platform settings records, bound to the full
destination hash. ESP uses its NVS settings backend and Linux uses its SQLite
settings backend. The key is independent of Team and Meshtastic/MeshCore channel
keys. Copying `config.tms` transfers group metadata but does not transfer this
shared-key record; provision the matching key separately on the other device.

The group editor accepts either:

- 64 hexadecimal digits: a 32-byte RNS Token key using AES-128-CBC.
- 128 hexadecimal digits: a 64-byte RNS Token key using AES-256-CBC.

Both modes include RNS Token authentication. Uppercase and lowercase hex are
accepted. Enter the key without spaces or separators. A missing, invalid or
unavailable key blocks encrypted group operation; an old destination entry
alone does not enable plaintext compatibility. The shared-key field requires
firmware containing the GROUP encryption update. Earlier two-field group forms
cannot provision an encrypted group.

Adding or editing a group is no longer gated solely on SD-card presence. It
requires Reticulum mode and available configuration/key storage. Removing the
card does not by itself clear the active group table or its stored keys.

ESP and Linux use the same GROUP Token formats. Linux sends one signed,
encrypted datagram over ready configured IP interfaces and integrated LoRa;
GROUP text must fit one Reticulum packet. `Sent` means a carrier accepted the
datagram. GROUP does not provide an individual recipient delivery proof.

Linux verifies the original author's signature after shared-key decryption. If
the author is unknown, it requests that author's delivery path and holds at most
four datagrams for up to 30 seconds while waiting for verified identity data.
Expired or unverifiable messages are dropped. Possession of the shared group
key does not substitute for author authentication.

Platform verification and remaining lifecycle work are tracked in the
[remediation status](reticulum/RNS_LXMF_REMEDIATION_STATUS.md).

## Directory Files And Legacy TSV Reference

Saved peers and discovered announces have separate ownership from configured
groups. Current firmware owns its binary peer directory at `/mesh/peers.bin`;
hand-edited contact TSV/JSON files are not the supported contact-import workflow.
Use Contacts or a verified announce/path response as described in the
[Contacts overview](../README.md#-contacts).

The TSV formats below document historical directory data and the bounded
legacy group migration input. They are not instructions to maintain a second
live group configuration beside `config.tms`. A tab-separated text file uses
actual tab characters between fields, rather than the literal string `<TAB>`.

### Announces

`announces.tsv` is the diagnostic announce archive format. Records originate
from destination-bound, signature-verified announces. This archive does not
define the configured group list or replace the current peer directory.

Each announce line has these fields:

```text
destination_hash<TAB>identity_hash<TAB>aspect<TAB>source<TAB>first_seen<TAB>last_seen<TAB>hops<TAB>path_response<TAB>local<TAB>delivery<TAB>propagation<TAB>display_name<TAB>raw_packet_hex<TAB>app_data_hex
```

`aspect` is usually `lxmf.delivery`, `lxmf.propagation`, `lxst.telephony`,
`nomadnetwork.node`, or `unknown`. Legacy `call.audio` announces may remain in
the diagnostic cache but are not a selectable product call protocol.
`source` is usually `runtime_rx` or `path_response`. `raw_packet_hex` stores
the verified raw Reticulum announce packet so future tooling can inspect what
was actually received. Historical archive readers use bounded projections
rather than treating an entire file as UI state.

### LXMF Addresses

`lxmf_addresses.tsv` describes the older text address-book format. Current
contact management uses the firmware-owned peer directory and its UI.

Each LXMF address line has these fields:

```text
destination_hash<TAB>identity_hash<TAB>enc_pub<TAB>sig_pub<TAB>alias<TAB>favorite<TAB>ignored<TAB>trusted<TAB>source<TAB>first_seen<TAB>last_seen
```

`destination_hash` is the 16-byte LXMF delivery destination hash shown as 32
hexadecimal characters. `enc_pub` and `sig_pub` are 32-byte Reticulum identity
public keys shown as 64 hexadecimal characters. `favorite`, `ignored`, and
`trusted` are user-side address-book flags. When the runtime refreshes an
address line from a new announce, it preserves those three flags.

These columns remain useful when inspecting old data. Creating this file is
not a supported way to add contacts to current firmware.

### Legacy Groups

`/trailmate/reticulum/groups.tsv` is a pre-TMS migration source. Its records
contain names and destinations, not shared encryption keys.

Each group line has exactly three fields:

```text
enabled<TAB>name<TAB>destination_hash
```

Do not type the literal string `<TAB>`. Press the Tab key or insert an actual
tab character between fields.

### Field Rules

`enabled`

- `1`, `true`, `yes`, and `enabled` mean the group is active.
- `0`, `false`, `no`, and `disabled` mean the group is inactive.
- Use one of those explicit values; malformed migration records require repair.
- Disabled groups remain valid file entries, but they are not shown in the
  Groups chat list.

`name`

- This is the display name shown in Contacts > Groups.
- Maximum length is 31 bytes.
- Measure UTF-8 names in bytes. Ten common three-byte Chinese characters use
  30 bytes and leave room for one ASCII character within the 31-byte limit.
- The name must not contain tabs.

`destination_hash`

- This is a 16-byte Reticulum destination hash written as 32 hexadecimal
  characters.
- Uppercase and lowercase hex are both accepted.
- Spaces, `:`, `-`, and `_` inside the hash are ignored by the parser, but the
  clean 32-character form is recommended.
- This must be the shared group destination hash that the other Reticulum node
  is also listening on. A normal LXMF peer delivery hash belongs in Nearby or
  Contacts single-peer chat, not in the Groups TSV unless that host has
  explicitly configured the same hash as a shared group destination.

### Legacy Example

```text
# Trail Mate Reticulum groups
version	1
1	Kunming Team	0123456789ABCDEF0123456789ABCDEF
1	Home Node	FEDCBA9876543210FEDCBA9876543210
0	Test Lab	00112233445566778899AABBCCDDEEFF
```

Notes:

- Lines starting with `#` are comments.
- Blank lines are ignored.
- `version<TAB>1` is optional, but recommended.
- Trail Mate currently supports up to 4 configured Reticulum groups.
- ESP migration validates the bounded file before importing its group table.
  Invalid data requires repair rather than silently creating replacement groups.

## Migrating An Older Installation

On an installation eligible for legacy migration, startup can import the old
group metadata into the modern configuration. ESP migration validates the old
file, materialises the working TMS configuration and retires the legacy source
after a successful sync. Linux imports the legacy file only when upgrading the
applicable older snapshot. A modern saved group list, including an intentionally
empty list, is not overwritten by reopening Contacts or applying mesh settings.

After migration, open each group and supply its shared key. The three-column
legacy file cannot contain or reconstruct that key. Keep subsequent edits in
the current group UI and normal working-configuration workflow.

## Adding From The Device UI

Contacts > Groups contains an Add row above the configured groups.

Tapping Add opens a Reticulum group configuration page with:

- `Name`
- `Destination hash`
- `Shared key: 64 or 128 hex digits`

Use a nonempty name within 31 UTF-8 bytes. The full destination is 32 hex
characters; the shared key must match the group owner's key. Save applies the
group configuration and refreshes the adapter's key cache. Group metadata follows
normal application configuration persistence, and the key has its separate
settings record.

For an existing group, open its action menu and select Settings. Leaving the key
blank retains a usable key already stored for that same destination. Supplying
a new key rotates it. The saved key is not prefilled into the editor. Coordinate
rotation across the group's members so their address and key continue to match.

Saving an existing destination updates that entry. Saving a different destination
creates another entry when a slot is available; it does not move the old key to
the new address. Delete the old group explicitly when it is no longer needed.
Delete asks to remove the group and its shared key, then reapplies mesh settings.
Factory Reset also includes the group-key settings namespace in its reset policy.

The configured list and shared-key records each have four slots. A save or delete
that cannot access or update key storage reports an error and keeps the editor
open. Resolve the storage error before retrying.

## Location And Realtime Sharing

Reticulum mode supports Trail Mate's team location business through LXMF
appdata. This is different from Meshtastic's native `POSITION_APP` packets.

When the active protocol is `Reticulum` and Team keys are available:

- Contacts > Team can send a current-location message.
- The team realtime track sampler can send `TEAM_TRACK_APP` updates.
- Incoming `TEAM_POSITION_APP` and `TEAM_TRACK_APP` packets are decoded by the
  Team service and shown through the Team UI/map stores.

Those packets are encrypted with the Trail Mate Team keys and carried inside
Reticulum/LXMF appdata. Other Trail Mate devices that know the same Team keys
can consume them. Generic Reticulum clients such as NomadNet or MeshChat may
see ordinary LXMF traffic, but they will not understand Trail Mate team
position payloads unless they implement the same Trail Mate appdata subset.

Reticulum Groups are LXMF shared destination chats. They currently carry text
messages. They do not currently send Trail Mate rich-location appdata to a
specific Reticulum group destination. That requires a future appdata send path
that can address a full Reticulum destination hash, or an explicit text-based
location format such as a `geo:` URI. This boundary avoids making Team
location sharing look like it was sent to a Reticulum group when it actually
uses the Team appdata channel.

## Troubleshooting

`No Reticulum groups`

The active application configuration contains no enabled group with a valid
destination. Add a group and its shared key using Contacts > Groups.

`Destination must be 32 hex chars`

The destination field did not decode to exactly 16 bytes. Remove extra text and
make sure the field contains 32 hexadecimal characters.

`Shared key required`

No usable key is stored for that destination. Enter the group's shared key;
migration or copying group metadata alone does not provision it.

`Key needs 64 or 128 hex digits`

The key is not exactly 32 or 64 bytes encoded as hex. Remove whitespace and
separators, and check its length with the group owner.

`Cannot save shared key` / `Cannot remove shared key`

The settings backend could not complete the operation, or its stored records
need repair. The edited group is not applied by this action. Resolve the storage
problem and retry.

`Group list full`

Four group entries are already configured. Edit the existing destination or
delete an unused group before adding another.

Messages sent from Groups are not received by another node

Make sure the other node is listening on the same shared group destination hash
with the same shared key and that the selected carrier can reach it.
Ordinary LXMF delivery peers are handled by Nearby or Contacts single-peer chat.
Check the target's GROUP validation status when using a build under remediation.

## Current Boundary

This guide covers Trail Mate's supported Reticulum group workflow. Network
interfaces and propagation configuration belong to the separate
[network configuration guide](reticulum_network_config.md).

Trail Mate's Wi-Fi carrier currently implements the standard Reticulum
TCPInterface packet framing so it can exchange raw Reticulum packets with a
configured Reticulum TCP gateway. It does not use the Meshtastic MQTT proxy
path.
