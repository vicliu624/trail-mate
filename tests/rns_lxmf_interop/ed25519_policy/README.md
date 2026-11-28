# Strict Ed25519 scalar admission

This scope follows the separately accepted arithmetic UB correction. It replaces
the legacy verifier's high-three-bit check with the RFC 8032 requirement `S < L`.
The 32-round little-endian unsigned subtraction uses one uint32 borrow and a
static 32-byte group-order constant. Each subtraction is in `[-256,255]` modulo
`2^32`, so bit 31 supplies the next borrow. No automatic frame/buffer, signed
overflow, signer change, curve replacement, or API change is introduced.

The probe compiles all eight production C units, the real MeshCore C++ crypto
port, and the C++ driver with ASan+UBSan and recovery disabled, without exclusions.
It checks standard signature bytes in both direct and MeshCore APIs, rejects
noncanonical scalars against pinned cryptography/OpenSSL, and classifies all
eight torsion points plus noncanonical point encodings. The point matrix compares
actual OpenSSL decisions; it does not assert that OpenSSL rejects every point
encoding disallowed by RFC 8032, or that every canonical low-order point must be
rejected. The scalar correction changes none of those point policies.

Primary references: [RFC 8032 verification](https://www.rfc-editor.org/rfc/rfc8032#section-5.1.7),
[point decoding](https://www.rfc-editor.org/rfc/rfc8032#section-5.1.3), and
[the five plain Ed25519 vectors](https://www.rfc-editor.org/rfc/rfc8032#section-7.1).
The order-eight generator and encodings were independently derived from the RFC
curve equations in the retained local classification diagnostic. Valid signers
already emit canonical scalars, so their signature and wire bytes remain equal.

```sh
cmake -S tests/rns_lxmf_interop/ed25519_policy -B .codex-build/ed25519_policy -G Ninja
cmake --build .codex-build/ed25519_policy -j 2
python tests/rns_lxmf_interop/reference_ed25519_policy.py \
  --probe "$PWD/.codex-build/ed25519_policy/ed25519_policy_probe" \
  --probe-local-file .codex-build/ed25519_policy/ed25519_policy_probe \
  --source-revision "$(git rev-parse HEAD)+WIP" --output /tmp/strict-ed25519.json
```

The driver follows the existing suite CLI convention and supports optional
`--wsl-distribution` and `--generation-manifest`. It records exact source, object,
binary, compile and corpus hashes and verifies stability. Native stderr must be
empty. All ten compiler commands must include both sanitizers without exclusions.

Each run also writes an `.esp-corpus.json` containing official RNS/LXMF canonical
and S+L packets. `--corpus-only` emits these without running a native probe.
Envelope cases include the existing ESP fixture commands for known/link/group
contexts, each full/tail. Announce cases contain complete path-response packets
and the official expected acceptance. The actual ESP fixture owner runs those
through its accept/ingestor entries under full C+C++ sanitizers and records
queue, identity/path/directory mutation, and negative-state preservation.
This crypto-only report does not claim that separate entry acceptance.

The earlier 3998-case UB-only report deliberately preserved the old verifier
behavior for the compatibility comparison. Its original source/binary manifest
remains historical evidence; subsequent strict-verifier sources cannot be bound
to that old report. Use this new report and the integrated entry report for the
strict policy change. Whole G05, full worker, Token/GROUP and remote CI evidence
remain separate integration responsibilities.
