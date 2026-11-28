# Legacy Ed25519 arithmetic regression

This probe exercises the actual eight vendor C translation units through a C++
driver. All nine units use ASan and UBSan with recovery disabled. There are no
source exclusions, suppressed checks, substituted crypto primitives, or skipped
MeshCore initialization paths. The production API and wire representations are
unchanged. `-fno-pie` / `-no-pie` controls executable layout; it does not disable a
sanitizer.

## Arithmetic correction and bounds

The original implementation is Orson Peters' portable Ed25519 implementation.
The pre-correction `fe.c`, `sc.c`, and `ge.c` have identical algorithm tokens to
upstream [revision b1f19fab4aebe607805620d25a5e42566ce46a0e](https://github.com/orlp/ed25519/tree/b1f19fab4aebe607805620d25a5e42566ce46a0e/src),
after removing comments, whitespace and includes. Its license is retained.

The correction changes only arithmetic with undefined C behavior:

- Negative signed carry left shifts become multiplication by the same radix.
  This covers `fe_mul`, `fe_sq`, `fe_sq2`, `fe_mul121666`, `fe_tobytes`,
  `sc_reduce`, and `sc_muladd`. Positive input loading in `fe_frombytes` stays
  unchanged.
- `select` computes twice a masked digit by multiplication. Its input digit is
  in `[-8,8]`, so that product is in `[-16,16]` and the absolute digit is `[0,8]`.
- `fe_tobytes` packs `h4 << 6` as unsigned arithmetic. After normalization,
  `h4` is in `[0,2^26-1]`; the shifted result can exceed `INT32_MAX` even though
  only its low byte is emitted. The unsigned conversion preserves that byte.

`bounds.py` evaluates conservative integer intervals over the actual source's
straight-line signed limb assignments and carry products. It uses the original
documented input limits, `33/20` or `11/10` times alternating 26/25-bit radices,
and arbitrary 64-/32-byte scalar inputs. The radix remainder identity tightens
each carry subtraction to `[-bias, radix-1-bias]`. Output byte packing is checked
by the separate integer oracle and sanitizers, rather than this interval audit.

| Function | Maximum absolute int32 assignment | Maximum absolute int64 assignment |
|---|---:|---:|
| `fe_mul`, `fe_sq` | 2,103,862,875 | 1,526,500,696,134,443,485 |
| `fe_sq2` | 2,103,862,875 | 3,053,001,392,268,886,970 |
| `fe_mul121666` | 73,819,750 | 8,981,356,246,327 |
| `fe_tobytes` | 73,819,788 | — |
| `sc_reduce` | — | 537,126,723,016,406 |
| `sc_muladd` | — | 1,125,899,839,733,761 |

All are representable. Signed right shift retains the original arithmetic-shift
assumption on the supported GCC/Clang targets. The change preserves the original
branches, loop structure, memory accesses and table selection. This is a source
structure review, not a formal machine-code timing proof.

## Independent controls

The deterministic corpus contains 3,998 cases:

- All five plain Ed25519 vectors in [RFC 8032 section 7.1](https://www.rfc-editor.org/rfc/rfc8032#section-7.1),
  including the 1,023-byte message; 128 further random seed/message pairs.
- 133 byte-identical key/signature comparisons and 133 valid verifications with
  pinned `cryptography==46.0.6` (OpenSSL backend); 655 invalid controls.
- 2,700 field/scalar operations against Python arbitrary-precision modular
  arithmetic, including negative limb extrema, all scalar bit positions,
  reductions near the group order, and randomized multiplication/addition.
- 64 MeshCore key exchanges against OpenSSL X25519 using the RFC 7748
  [Edwards-to-Montgomery coordinate map](https://www.rfc-editor.org/rfc/rfc7748#section-4.1).
- 313 explicit policy observations for noncanonical scalars, malformed encodings
  and low-order points. These retain the previous verifier behavior.

The legacy verifier accepts the 133 `S+L` signatures in this corpus, although
[RFC 8032 section 5.1.7](https://www.rfc-editor.org/rfc/rfc8032#section-5.1.7)
requires `S < L`. Additional encoding observations are recorded per case with
the OpenSSL decision. Canonical low-order points are distinguished from invalid
encodings; the RFC permits either its cofactored equation or the stronger
equation. This arithmetic correction does not establish full RFC verifier
conformance or change validation policy. The finding is tracked under G05/#134.

## Standalone use and integration

```sh
cmake -S tests/rns_lxmf_interop/ed25519_arithmetic -B .codex-build/ed25519_arithmetic -G Ninja
cmake --build .codex-build/ed25519_arithmetic -j 2
python tests/rns_lxmf_interop/reference_ed25519_arithmetic.py \
  --probe "$PWD/.codex-build/ed25519_arithmetic/ed25519_arithmetic_probe" \
  --probe-local-file .codex-build/ed25519_arithmetic/ed25519_arithmetic_probe \
  --source-revision "$(git rev-parse HEAD)+WIP" --output /tmp/ed25519-review.json
```

Root integration uses `add_subdirectory(ed25519_arithmetic)` and invokes the
same reference driver. It accepts the existing suite's `--probe`,
`--probe-local-file`, `--source-revision`, `--output`, and optional
`--wsl-distribution` convention. `--generation-manifest` selects a nondefault
manifest location. On WSL a Python wrapper separates launcher diagnostics from
native probe stderr and preserves the native exit status. Native stderr must be
empty. Running the reference driver does not rebuild anything.

The configuration manifest hashes explicit production units, headers, test code
and vectors. The report verifies those hashes before and after replay, records
the binary, object and compile-command hashes, and rejects objects older than
their compiled source/headers or a link older than its objects. It checks all
nine compile commands contain both sanitizers without exclusions.

Optional `--baseline-probe` and `--baseline-local-file` compare every output
with a pre-correction binary. That diagnostic-only binary is compiled without
sanitizers because the preserved source contains the original UB. It is never
used as sanitizer acceptance evidence or as a supported build configuration.
Its sources, flags and hash are retained in the local comparison manifest.

Full Linux worker, Token/GROUP, firmware and remote CI acceptance are separate
integration evidence. No PlatformIO build or device action belongs to this probe.
