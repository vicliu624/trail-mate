# Linux propagated ratchets (G02)

This standalone target builds the current Linux common C/C++ runtime with
GCC/Clang ASan and UBSan, including the legacy Ed25519 C sources. The first
full-worker run reproduced known signed-shift UB at `fe.c:720` during MeshCore
identity initialization, before reaching G02 encryption. Full-worker acceptance
requires the real legacy-C repair tracked with G05/#134 and a complete replay.
The original failure is retained; no sanitizer exception is used here. Linked
helper libraries retain their own CMake flags. It runs the complete
`LinuxMeshWorker` through its normal send
API. An ABI observer forwards every encoder argument unchanged to the production
`LinuxReticulumLinks::encodePropagatedText` and records the actual selected key,
result and ciphertext. It does not replace the worker, upload owner or encoder.

The official oracle is pinned to RNS 1.6.0 and LXMF 1.3.0. Positive announcements
come from `Destination.announce`, including a real ratchet rotation. Adversarial
announcements use the official packet/signing APIs and have valid signatures,
except for the deliberate forged-signature control. Decryption checks both
`Identity.decrypt(..., enforce_ratchets=True)` and an enforcing official
`Destination`, followed by official LXMF signature and original-hash verification.
Successful ratchet ciphertext must fail base-key-only decryption. The existing
default-public64 probe is retained as the opposite control.

## Run

From the repository root on Linux, with the pinned Python packages available:

```sh
cmake -S tests/rns_lxmf_interop/linux_ratchets \
  -B .codex-build/rns-acceptance/linux_ratchets -DCMAKE_BUILD_TYPE=Debug
cmake --build .codex-build/rns-acceptance/linux_ratchets \
  --target linux_ratchets_acceptance --parallel 6
python tests/rns_lxmf_interop/reference_linux_ratchets.py \
  --probe .codex-build/rns-acceptance/linux_ratchets/linux_ratchets \
  --build-dir .codex-build/rns-acceptance/linux_ratchets \
  --scratch .tmp/20261112-rns-acceptance/linux_ratchets \
  --output .tmp/20261112-rns-acceptance/linux_ratchets/result.json
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  .codex-build/rns-acceptance/linux_ratchets/linux_ratchets_upload
python tests/rns_lxmf_interop/reference_linux_paths.py \
  --probe .codex-build/rns-acceptance/linux_ratchets/linux_ratchets_legacy \
  --source-revision "$(git rev-parse HEAD)" \
  --output .tmp/20261112-rns-acceptance/linux_ratchets/legacy.json \
  --require-compatible
```

`--build-dir` defaults to the local executable parent and discovers a root
compile catalogue upwards. `--scratch` defaults to a dedicated temporary
subdirectory beside the JSON report. `--source-revision` is accepted, or defaults
to the current Git HEAD. `--rebuild` requests a final standalone incremental
acceptance build and rejects changing inputs; a root CI runner that already
built the targets should omit it. The source manifest selects only this probe,
the actual GNU-link-map archive members and their exact Makefiles depfiles, and does not
claim execution coverage of other targets in a unified build cache.

On Windows, run CMake through WSL and use the pinned Windows Python environment
for the oracle. Pass local Windows paths for `--probe` and `--build-dir`, plus
`--wsl-distribution Ubuntu-24.04`; the oracle maps paths for its Linux child.
The standard runner form also accepts a WSL-native `--probe` together with
`--probe-local-file` for the local binary hash and default build directory.
Quote PowerShell `-D...` arguments containing paths. A cached pinned TMAP source
can be supplied with CMake's `FETCHCONTENT_SOURCE_DIR_TRAILMATE_TMAP` override.
The main interop CMake/runner is intentionally not modified by this task.
Beyond the existing RNS CI dependencies (OpenSSL, SQLite, zlib and bzip2), the
full common-runtime composition requires `libcurl4-openssl-dev`, `libjpeg-dev`,
`libpng-dev` and `libarchive-dev` on Ubuntu. It does not enable SDL/LVGL, media,
GIO or LR2021. TMAP is the existing SHA256-pinned FetchContent dependency.

## Policy and evidence boundary

- The directory retains the locally observed receipt time from a signature- and
  destination-validated announce, together with the advertised public ratchet.
  The encoder still binds the recipient destination to its stable public64.
- A ratchet is current while `0 <= now - receipt < 30 days`, matching
  `RNS.Identity.RATCHET_EXPIRY`. Missing or expired ratchets explicitly permit
  base-key compatibility. This fallback cannot reach an enforcing peer.
- A known ratchet with unavailable UTC, zero receipt time, or a receipt in the
  future blocks propagated enqueue. The same policy applies after cold recall;
  a later clock recovery or newly verified receipt is required to establish age.
  This target does not attest the platform clock-quality provenance owned by F06.
- A current low-order key reaches production X25519 and fails without retrying
  the identity key. An explicit all-zero encoder input likewise fails. Linux
  ingress rejects an all-zero advertised ratchet after verifying the signature
  and before route learning/projection; a previous valid state is preserved.
  A rejected first announce creates neither a peer nor a usable route, and its
  worker send remains unresolved without emitting base-key ciphertext.
- Real ingress, shared projection, production Linux directory flush/file bytes,
  independent `MeshPeerDirectoryCore` reopen, and a second OS-process restart are
  exercised. The ingress identity has separate fixture storage; the worker uses
  its actual persistent product identity and reads the same peer directory.
- The radio port supplies software readiness only. No physical RF, PN network
  Link/Resource upload, PN postage, recipient inbox/stamp admission, remote CI,
  device firmware or release acceptance is claimed here. Upload postage and
  recipient LXMF postage remain separate requirements.

The JSON report records process exit codes/stderr, the exact source dependencies
(including generated and pinned source-cache inputs), binary SHA256, compiler
command/cache hashes, official Python source hashes, and stability before/after
oracle execution. Build logs and the build's terminal exit code must accompany
the report; source stability during the final incremental rebuild must also be
checked when accepting a shared working directory.
