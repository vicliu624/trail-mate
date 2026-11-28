# Shared delivery-postage owner controls

This standalone target exercises the production `DeliveryPostageOwner` with the
existing `DeliveryStampJob` and rweather software SHA implementation. It links
no Linux common archive and changes no Worker, Links, Adapter or ticket provider.
The official oracle is pinned to RNS 1.6.0, LXMF 1.3.0 and cryptography 46.0.6.

From the repository root on Linux, with the pinned Python packages available:

```sh
cmake -S tests/rns_lxmf_interop/linux_esp_delivery_postage \
  -B .codex-build/rns-acceptance/linux-esp-delivery-postage \
  -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build .codex-build/rns-acceptance/linux-esp-delivery-postage \
  --target linux_esp_delivery_postage --parallel 2 -- -d keepdepfile
python tests/rns_lxmf_interop/linux_esp_delivery_postage/reference.py \
  --probe .codex-build/rns-acceptance/linux-esp-delivery-postage/linux_esp_delivery_postage \
  --output .tmp/20261113-delivery-postage-owner/official.json
```

`CRYPTO` is a CMake cache path to the existing rweather dependency; its default
uses the repository's current PlatformIO dependency cache. The target compiles
four C++ translation units, all with ASan, UBSan, assertions and stack-usage
output. On Windows, build through WSL and run the oracle with the pinned Windows
Python, adding `--wsl-distribution Ubuntu-24.04` and a local Windows probe path.
No build timeout or allocation-pressure driver is part of these controls.

## Producer and dispatch contract

The owner must live in member or static storage on ESP. Its finite profiles are:

| Profile | Final signed envelope limit | Canonical hash input per poll |
| --- | ---: | ---: |
| `Profile::Esp` (default) | 65,536 bytes | 1,024 bytes |
| `Profile::Linux` | 3,145,728 bytes | 8,192 bytes |

The Linux profile preserves the existing enclosing-message range. A caller
adopts one already signed canonical array4 buffer, with its final stamp tail
reserved inside the selected ceiling: 18 bytes for a ticket, 34 bytes for PoW,
and none for an unstamped message. The text-length check alone does not establish
that this final tail fits. `envelopeLimit()` and `hashBytesPerPoll()` expose the
selected limits; the original static constants describe the default ESP profile.
Unknown profile values fail closed. Polling does not allocate or reallocate the
retained buffer. The binding contains the independent canonical
`destination16 || source16 || array4` hash, full source and destination, message,
generation, cost snapshot and original deadline. The owner hashes its retained
bytes against that canonical hash before exposing Ready. Arbitrary presigned
MessagePack normalization is outside this contract.

A supplied live ticket takes precedence before PoW cost validation, cost caps,
entropy or `Job.begin`, including for an explicit None cost or an above-cap PoW
cost. Sixteen zero ticket bytes are valid. Its key, finite strict expiry and
nonzero provider request binding are copied; stale or invalid supplied tickets
fail without silently switching the prepared message to another postage path.
Every poll, Ready inspection and handoff receives the consumer's current binding,
current provider request and explicit trusted-clock observation. The provider
request epoch is separate from the job generation; the owner compares the values
supplied by the consumer and does not prove those two epochs are identical.

The signed fields, signature, timestamp and canonical hash survive preparation
and repeated Preparing/Busy attempts. Adding a stamp changes only the array4
header to array5 and appends a binary fifth field containing 16 or 32 bytes. Official LXMF repacks
the first four fields when decoding a fifth field; the negative noncanonical
control exercises that distinction explicitly.

`tryHandoff` validates again before lending the buffer and expected hash to a
synchronous callback. The callback must not yield or retain borrowed views:

- `Retained` means Preparing/Busy and preserves identical bytes, pointer and
  capacity. In-place byte immutability is a trusted callback obligation; the
  owner detects pointer, size and capacity changes.
- `Transferred` means an actual queue movement, completed synchronous send/copy,
  or an already-owned duplicate. Clearing happens after the callback returns.
  Cancellation cannot imply that an accepted transfer was rolled back.
- `Failed` clears the owner after the callback returns. Reentrant cancellation
  defers storage mutation until the borrowed attempt has ended.

The real callback must also check its current transport generation. A const
Ready view ends before the next owner operation. The actual transport encryption
count and real Linux/ESP callback behavior require separate caller integration.

## Evidence and limits

The native control covers wrong binding and canonical hash, cost revisions,
deadline wrap, cancel/reset, strict expiry after Ready, stale current ticket
requests, untrusted clocks, ticket precedence, insufficient tail capacity,
oversized retained capacity, retained/moved/copied handoff, and reentrant cancel.
Official fixtures independently verify the signature, unchanged signed fields,
timestamp/hash, no-stamp array4, ticket16 and PoW32. A nonzero-cost control checks
the exact first valid nonce and every preceding failed candidate against the
official 3,000-round workblock; the explicit zero-cost control remains separate.
The ticket and None/above-cap
controls use failed entropy to establish that ticket mode does not enter PoW.

Poll limits are separate stage limits: up to the selected profile's canonical
input quantum, four expansion rounds and 256 candidates. Ticket completion additionally hashes its
fixed 48-byte material. These bounds are not a wall-time guarantee; terminal
cleanup can wipe the retained payload up to the selected ceiling. Receipts retain
actual capacities, metadata layout, flags, depfiles, object/ELF/map hashes, raw
streams and official-source hashes.

The near-cap Linux control actually paces default-profile polling every 20 ms,
using the existing direct admission deadline of 45,000 ms without resetting it
while hashing. The observed Ready time was 22,640 ms for a 3,145,728-byte final
envelope; the longest observed poll was 1,088 microseconds. This is an isolated
host observation with a full owner budget available at adoption, not a guarantee
for queue, signing, storage, scheduler or network preparation delays. PN-first
callers retain their existing 900,000 ms deadline. A profile never extends either
deadline, and nonzero/high-cost search may correctly expire.

The measured host owner is 1,096 bytes, including its 696-byte job; the software
SHA context is 128 bytes. These values do not establish ESP ABI, stack or peak
memory fit. F02 owner/peer-cache growth and multiplicity require a separate actual
ESP/common RAM ledger. G01's 8 KiB network-engine budget is a different scope,
not a total protocol RAM allowance. A profile grants no payload reservation:
the ESP caller retains resource-admission accounting for actual capacities
within its global 3 MiB allocation budget. Linux retains its separate wire
ceiling and queue bounds, with actual producer/encryption copies reported; this
profile does not introduce a total 3 MiB Linux heap cap. This target supplies no physical ESP/RF,
real provider/Worker, whole release or publication acceptance.
