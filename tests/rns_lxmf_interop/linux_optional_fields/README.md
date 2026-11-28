# Linux optional-field ordinary-message add-on

This is a separately sealed F11 corpus and Python producer. It imports the
unchanged frozen incoming driver's `Native`, `WorkerPeer`, and strong runtime
handoff guard. It uses the same handed-off `linux_incoming_worker` executable
and `linux_ratchet_runtime` archive. It does not add a C++ translation unit,
configure/build another target, edit the QA driver, or relabel its old receipt.

The original actual-worker matrix must first succeed on that exact runtime,
probe, source and generation manifest. Its receipt and SHA-256 are mandatory
inputs. This add-on checks the original successful cases, native process exits,
sanitizer/stability records, full build/source bindings and all input hashes
before starting its own native process. All original malformed, custom-data
and hash negative controls remain in the original driver with unchanged scope.

The four positive cases contain a nonempty Unicode title and distinct body:

| Wire path | Optional fields | Claim |
| --- | --- | --- |
| Packet | Standard telemetry `0x02` containing opaque bytes | Ordinary text classification, not sensor semantics |
| Packet | Standard ticket `0x0C`, `[future expiry, 16 bytes]` | Format coexistence, not ticket-provider authentication/use |
| Packet | Standard thread `0x08` plus unknown `0x70` | Future noncustom field tolerance; `0x70` is unallocated/reserved |
| Resource | Combined fields plus standard quote `0x31` of 1200 UTF-8 bytes | Resource carries the same ordinary body/identity/hash |

The official pinned LXMF SDK packs and unpacks each envelope and validates its
signature, full hash, source/destination, title, body and field values. The
producer then sends official Packet/Resource bytes through the actual worker's
loopback TCP ingress and pumps its actual ChatService. Before the business
commit there must be no valid delivery proof. After the real commit, the
official peer must validate the proof and a read-only, explicitly closed SQLite
reader checks the exact body, author destination/identity, full 32-byte message
hash, received-hash row, incoming status and single unread increment.

All four original envelopes are retransmitted over a fresh process/Link using
the same persistent identity and database. The proof must validate again, with
the complete chat rows/hash ledger/unread projection unchanged. This adds eight
positive assertions; it does not replace the original queue and failure matrix.

The current product maps `payload.content` to `ChatMessage.text` and has no title
column. Each receipt therefore explicitly says `title_authenticated=true`,
`title_persisted=false`, and `content_only_mapping=true`. It never concatenates
titles, quote, telemetry or other metadata into the body or invents a metadata
UI. The transmitted signature/hash still covers that nonempty title and fields.

Run in the same Linux environment as the eligible parent handoff. Use actual
parent paths and the original successful worker receipt, for example:

```sh
python /path/to/reference_linux_optional_fields.py \
  --frozen-root /path/to/frozen/trail-mate \
  --probe /path/from/handoff/linux_incoming_worker \
  --probe-local-file /path/from/handoff/linux_incoming_worker \
  --generation-manifest /path/from/handoff/generation_manifest.json \
  --runtime-archive /path/from/handoff/liblinux_ratchet_runtime.a \
  --runtime-manifest /path/from/parent/handoff.json \
  --baseline-receipt /path/to/original-worker-result.json \
  --baseline-sha256 ACTUAL_SUCCESSFUL_RECEIPT_SHA256 \
  --source-revision FULL_PARENT_GIT_COMMIT \
  --state-directory /fresh/caller-owned/f11-state \
  --output /caller-owned/f11-result.json
```

The script requires an empty/fresh state directory and refuses to overwrite a
receipt or wire directory. It retains raw signed `.lxm` files, native transcripts
and diagnostics, the two terminated process records, exact prior receipt hash,
all original source/build bindings and separate producer/corpus/README hashes.
`title_persisted=false` is an explicit product boundary, not an unsuccessful
storage assertion or a reason to change the schema during this acceptance work.

The recorded 7ed28eae runtime replay passes all eight delivery/cold-duplicate
checks with two native processes exiting zero and empty native diagnostics. It
uses the exact eligible compiled producer, its successful original26-case
baseline and pinned official SDK. The separately reviewed consumer receipt has
SHA-256 `646cbc81be08fc15b71f67b4d6d0ffc37f1c5ffd4e0ca68ce6e9a8097fa5150d`;
the underlying actual execution receipt is
`5268795a755cf55a1a822ff8b3ed90317dd333f7c4df55a2f8d13c5781587398`.
The three tested source files are retained separately, before this documentation
update. These results retain their 7ed source/artifact identity and do not become
passes for a later compiled producer automatically. Whole F11 original-criteria
acceptance also uses its separately reviewed ordinary ESP/Linux formal coverage.
