# ESP peer interoperability probe

This host target compiles complete methods extracted from the current ESP
adapter without rewriting their control flow. The generated manifest records
the original sources and extracted fragments. Shared packet codecs,
announcement verification/projection, session ownership, delivery planning,
signature verification/signing, resource owners, directory codec/reload and
incoming queues are production code.

The Python references use pinned official RNS/LXMF peers. Envelope and author
cases consume corpus JSON produced by the other reference scripts in the same
suite invocation and revalidate their wire bytes with official LXMF. The Link
reference creates its peer, announcements, handshake, received messages and
packet proofs during each run. It covers the public unknown-recipient send
path over a LoRa-only carrier, direct and routed Header2 paths, key recall,
real Link establishment, deferred text delivery, identification and exactly-once
delivery outcomes. Separate ratchet cases exercise direct opportunistic send.

Explicit collaborators are the carrier capture/availability, hop metadata,
monotonic time, memory blob I/O, optional unrelated application callbacks,
event sink and OpenSSL X25519 host port. Test keys and ephemeral bytes are
deterministic fixtures. The actual ESP Ed25519 C implementation and shared
HKDF/Token code remain linked. Official Link watchdog scheduling, registration
and physical statistics are replaced at their environment boundaries. Wire
validation, handshake, encryption/decryption, LXMF parsing and proof generation
are official production Python code.

This is software interoperability evidence. It does not certify physical RF,
audio, sockets, flash durability or hardware entropy. Optional unrelated
Nomad, voice, large-resource and propagation paths deliberately fail if called.
Network-stamp enforcement belongs to the separate network-stamp matrix.

The root CMake target builds `esp_peer_interop/esp_envelope` with ASan/UBSan.
ASan and UBSan instrument every C and C++ translation unit, including the
vendored ESP Ed25519 implementation. The excluded VMP voice callback fails if
called, and its routing constant is extracted from the current production header.
For a standalone diagnostic build, configure this directory directly. Reuse one
build cache and reconfigure it when changing the source root. Source includes
are configure dependencies; each generated fragment and repository dependency
is hashed in `generation_manifest.json`. References enforce the oracle pins,
reject stale source/generated inputs and mismatched corpus revision labels,
and record the binary hash, complete command, source revision,
oracle versions, corpus hashes and before/after stability.

All three reference drivers support `--help`. Supply the native `--probe` path,
its host-visible `--probe-local-file`, `--source-revision`, and `--output`.
`--generation-manifest` defaults to the binary's sibling manifest. On Windows,
also supply `--wsl-distribution` and use a WSL-native path for `--probe`.

The suite must generate the following corpora in its current output directory
before these references run:

| Reference | Required arguments |
| --- | --- |
| `reference_esp_envelope.py` | `--linux-corpus reference_linux_paths.json --boundary-corpus reference_messagepack_boundaries.json --key-corpus reference_key_semantics.json` |
| `reference_esp_author_recall.py` | `--linux-corpus reference_linux_paths.json` |
| `reference_esp_author_recall.py --public-sender` | Same Linux corpus; use a distinct result filename |
| `reference_esp_link_discovery.py` | No corpus; generates fresh official fixtures |

The optional author driver `--outgoing` mode isolates the lower-level signing
and route path. The public-sender mode executes the real public dispatcher and
an official ratchet-enforcing recipient. Passing a parent commit as
`--source-revision` labels a WIP checkpoint; the manifest identifies the exact
uncommitted inputs. A passing host report does not assert remote CI success or
accept the whole F01, F05 or F11 requirement.

For strict announcement signature-policy controls, the native probe also accepts
`announce_only HEX_PACKET` on stdin. Each line creates a fresh adapter and feeds
the original packet into the complete production `AnnounceIngestor`. No author
key is injected. A rejected signature produces an ordinary observation rather
than an assertion failure. The output has fourteen whitespace-separated fields:

`ANNOUNCE parsed handled accepted learned registry_count path_present persisted reopened recalled blob_bytes destination_hex recalled_public64_hex reason_hex`

Accepted announcements pass through the actual directory record/flush codec,
then the registry is cleared and the actual adapter cold-recall method reloads
from a reopened directory. Rejection controls can assert zero learned peers,
routes and saved bytes. The blob store is the same in-memory environment port;
this mode proves persistence-codec admission, not physical flash durability.
The strict-policy official corpus and root runner wiring are supplied by their
respective owners.
