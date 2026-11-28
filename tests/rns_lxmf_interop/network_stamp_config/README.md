# G01 configuration codec checkpoint

This standalone target covers the C domain, TMS codec and holder work. It does
not establish runtime activation, egress generation or complete issue acceptance.
The licensing publication hold remains in effect.

`NetworkStampConfig` contains eight independent booleans and five unsigned Q8.8
values. Defaults follow the pinned RNS profile: announce/PR checking enabled,
all enforcement flags disabled, destination/PR emission disabled, LR emission
enabled and unconditional LR emission disabled. LR enforcement is independent
of announce/PR checking.

| Value | Default Q8.8 | Range |
| --- | ---: | ---: |
| Required destination cost | 6016 (23.5) | 0–25600 |
| Emitted destination value | 6400 (25) | 0–25600 |
| Required path-request cost | 4045 (15.8 quantized) | 0–25600 |
| Emitted path-request value | 4045 (15.8 quantized) | 0–25600 |
| Required link-request cost | 3200 (12.5) | 0–10240 |

The optional `rt.net.stamps.*` section has its own version 1 record and a
14-bit presence mask. Existing network version 1, the 58-bit network mask,
IFAC presence and storage identifiers remain intact. Only a completely absent
stamp section migrates to the explicit default profile. Any present section
requires all 14 records exactly once. Unknown stamp keys, unsupported versions,
partial sections, incorrect scalar types and out-of-range values are rejected
before a candidate replaces the caller's configuration.

The main program exercises actual LinuxNetworkStore encode/decode, including
preservation of caller output on rejection. Separate processes write and read
an encoded document; this is not a SQLite durability test. Other small targets
exercise the existing network-record compatibility suite, complete native TMS
documents, and unchanged extracted ESP codec wrappers. The actual ESP
schema-2 extension condition is checked so stamp-only data cannot take the
legacy no-extension shortcut.

`run.py` creates a hashed source copy before configuring only this directory.
It records every command, terminal exit, log hash and binary hash, and checks
the copied inputs after execution. It uses native Linux tools directly on Linux
and WSL on Windows. ASan and UBSan are enabled. No common runtime archive, full
interop suite, PlatformIO build, device operation or publication is started.

Compile-only ESP layout evidence is recorded separately. The 18-byte stamp
configuration grows each complete NetworkConfig by 20 bytes including alignment;
each actual ESP ParseState grows by 24 bytes including its independent mask and
alignment. Every live configuration copy must be counted individually. These
declaration sizes do not establish actual placement, stack/heap peak, timing or
the complete G01 8 KiB budget. Worker/carrier activation and cancellation remain
subject to the separately coordinated runtime window.
