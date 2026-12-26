# Linux APRS engineering deployment

## Installed candidate (1.3.0-rc.1)

The installed application and Linux font/language packages are both
`1.3.0~rc.1`. The embedded/application-builder version is `1.3.0-rc.1`, and the
target stable release is `1.3.0`, based on the user-confirmed published stable
baseline `1.2.3`. The former unreleased `1.2.4` fixes now belong to the 1.3.0
candidate changelog. This is not a published stable release.

Both package digests, dpkg verification, embedded version, installed executable
hash, retained application resources and the normal desktop entry pass. The
installed launcher runs as pi with normal user data, reaches UI ready and exits
zero after ten seconds. Its logind delay inhibitor is present during execution
and released afterward. Simplified Chinese has the current 1,330-key table;
only released locales are shipped. The existing four font binaries are unchanged.

The candidate capture executable also passes English/Simplified-Chinese
Radio/Diagnostics/Identity/Conversation roundtrips using the installed
`/usr/share/trailmate/packs` resources and independent private settings. The log
requires 1,330 loaded strings. The installed-resource Radio and Conversation
renders were inspected; source callsigns and message content remain unchanged.
See [installed-locale evidence](aprs-1.3.0-rc.1-installed-locale-evidence.json).

The full pre-install user-data/font/application backup is retained under
`/var/backups/trailmate-cardputer-zero/before-1.3.0-rc.1`. No private test fixtures
were imported into normal state. The earlier engineering-number package failed
to build because the system temporary filesystem was too small; it was not
installed. The candidate uses the SD-backed packaging temporary directory.

See [candidate deployment evidence](linux-aprs-1.3.0-rc.1-deployment-evidence.json).
Stable production-profile Bluetooth, native end-to-end RF and physical keyboard/
LCD acceptance remain open. ESP32 APRS remains disabled.

## Previous installed development build (dev14)

Dev14 used `trailmate 1.2.4+aprs.20261202.14`. Connection and
diagnostic labels now follow live radio snapshots without rebuilding the page.
Paused and Scanning have explicit names; firmware and RX/loss counters update
in place. Native pause/resume and delayed private-GIO diagnostic cases pass,
along with all 18 existing editor/display/symbol regressions.
Normal launcher/hash, UI-ready, clean-exit and retained-resource checks pass.
User data is backed up; dev13 remains available for rollback. ESP32 APRS stays
disabled and stable physical radio acceptance remains open.
See [dev14 deployment evidence](linux-aprs-dev14-deployment-evidence.json).

## Previous dev13 qualification record

The installed package is `trailmate 1.2.4+aprs.20261202.13`. Page navigation
now runs before widget defaults, so moving checkbox focus cannot change values.
Selection summaries use All, None or selected counts instead of raw masks.
Eighteen private ARM64 UI cases pass, including editor save/cancel/error paths,
live-age and display settings, and symbol menu/overlay regressions.
Normal launcher startup, installed hashes, dpkg verification and retained resources
pass. User data is backed up and dev12 is retained for rollback. ESP32 APRS
remains disabled; stable native radio acceptance is still open.
See [dev13 deployment evidence](linux-aprs-dev13-deployment-evidence.json).

## Previous dev12 qualification record

The installed package is `trailmate 1.2.4+aprs.20261202.12`. Node info reception
age now updates in place while preserving focus, scroll and packet identity. Eight
private-store ARM64 UI cases pass, including independent display options.
Normal launcher startup, installed hashes, dpkg verification and retained resources
pass. User data is backed up; dev11 remains available for rollback.
ESP32 APRS remains disabled. Stable native radio acceptance remains open.
See [dev12 deployment evidence](linux-aprs-dev12-deployment-evidence.json).

## Previous dev11 qualification record

Cardputer Zero at `192.168.50.202` has `trailmate 1.2.4+aprs.20261202.11`
installed through dpkg. It remains a Linux-only engineering build from dirty
branch `feature/aprs-radio-extensions`, based on
`00a606ffb216243933d47e8d4959f3f48bc7afaf`. ESP32 APRS remains disabled.

Dev11 wires the existing Show age, Show distance and Show path settings into
APRS contact cards and Node info. Callsign/metadata keyboard focus can reach
the complete Message button and return to the callsign. Four private native
320x170 cases, the received-summary regression, both ARM64 frontend builds,
ESP stack hygiene and an ESP32 Pager build pass. See
[display-policy evidence](aprs-display-policy-validation.md).

The installed package is
`/home/pi/trailmate-aprs-integration/trailmate_1.2.4+aprs.20261202.11_arm64.deb`,
SHA256 `3f69a5d778b12c76d25bcdc3f25061b27a8ca459106e5f4d3c49bcbcf4b67043`.
The root-protected backup is
`/var/backups/trailmate-cardputer-zero/aprs-20261202-before-dev11`.
The hash-verified dev10 package remains available for rollback. Dpkg dry-run,
install, verification and retained-resource audit pass. Only the two application
executables and build manifest differ from dev10.

| Current executable | SHA256 |
| --- | --- |
| `trailmate-cardputer-zero` | `561d494b7f4356ab033255731af787c78a991bb0e6d401cd4e587255324a5a14` |
| `trailmate-cardputer-zero-fbdev` | `58f9908438ef62787e724a34b3dbfc3c3c2e66ffea245fc9a1760282e784e4b5` |

The normal pi-user launcher executes the installed hash, reaches
`[BOOT][UI] ready waking=0`, and exits 0. Real logind lists its delay inhibitor
during execution and releases it after exit. Desktop entry, launcher, display
configuration and resources are preserved; private fixtures are not imported
into normal user state. [Dev11 deployment evidence](linux-aprs-dev11-deployment-evidence.json)
records this limited qualification. Physical handoff/keyboard/LCD, actual OS
suspend and stable native radio interoperability remain unqualified.

## Previous dev10 qualification record

The preceding build was `trailmate 1.2.4+aprs.20261202.10`, installed through
dpkg. It was an engineering build from dirty branch
`feature/aprs-radio-extensions`, based on
`00a606ffb216243933d47e8d4959f3f48bc7afaf`. ESP32 APRS remains disabled.

Dev10 adds the native logind sleep/resume owner and bounded delay inhibitor.
It also includes the remaining shared phone-engine retirement and PlatformIO
Linux-library exclusion. Configuration compatibility is retained. Native
alternate-symbol input, cancel, save and separate-process reload pass in the
nonshipping capture tool. The Windows fallback runtime, two native GIO/FD
sleep cases and four private BlueZ regression cases pass. Both ARM64 frontends
build successfully.

The installed package is
`/home/pi/trailmate-aprs-integration/trailmate_1.2.4+aprs.20261202.10_arm64.deb`,
SHA256 `f3e5a80731bbc8c07853eeb3f6f5e762ba3dc0a4e17d5c9bfef8aee67e062632`.
The root-protected backup is
`/var/backups/trailmate-cardputer-zero/aprs-20261202-before-dev10`.
The hash-verified dev9 package remains available for rollback. Dpkg dry-run,
install, verification and retained-resource audit pass; only the two application
executables and build manifest differ from dev9.

| Current executable | SHA256 |
| --- | --- |
| `trailmate-cardputer-zero` | `5c5ae4b3722679b9e6b3fd036a0d353807c11ca98d414b1a87a9cc8ac86a0387` |
| `trailmate-cardputer-zero-fbdev` | `26e05581627a6aaf748a731721d8f623e23f22e28e35fabbbab8b8eef52e0828` |

The ordinary pi-user launcher executes the installed hash, reaches
`[BOOT][UI] ready waking=0`, and exits 0 after ten seconds. Real logind lists
this process's `sleep`/`delay` inhibitor while it runs; the inhibitor is absent
after exit. User data, desktop entry, launcher and display settings remain in
place. [Dev10 deployment evidence](linux-aprs-dev10-deployment-evidence.json)
records this qualification. Cardputer Zero reports `CanSuspend=na`, so no
actual OS suspend was attempted. Physical APPLaunch handoff, keyboard/LCD and
stable native radio interoperability remain unqualified.

## Previous dev9 qualification record

The preceding Linux-only APRS development build was installed on Cardputer Zero
through dpkg as `trailmate 1.2.4+aprs.20261202.9`. This was an engineering
build from dirty branch `feature/aprs-radio-extensions`, based on
`00a606ffb216243933d47e8d4959f3f48bc7afaf`, not a release-qualified artifact.
ESP32 APRS remains disabled.

Dev9 adds durable message intent before asynchronous transport handoff, bounded
transient admission retries, conservative recovery after rollback failure, and
valid remote receipt handling after local persistence errors and process restart.
Windows and target ARM64 core regressions pass. Private GIO baseline, delayed
local replies and connection/owner recovery pass. The ESP stack guard passes.
See [transaction evidence](aprs-outbound-intent-evidence.json) and
[late-receipt evidence](aprs-late-receipt-evidence.json).

The current package is
`/home/pi/trailmate-aprs-integration/trailmate_1.2.4+aprs.20261202.9_arm64.deb`,
SHA256 `117574cdd96c7edf01cf7025fecd818114eb7b7f5e4e1615b5006732fd397e86`.
The fresh root-protected backup is
`/var/backups/trailmate-cardputer-zero/aprs-20261202-before-dev9`.
Package, installed-file and retained-resource checks pass. Compared with dev8,
only the two application executables and build manifest change.

| Current executable | SHA256 |
| --- | --- |
| `trailmate-cardputer-zero` | `0716066de130d111a031c803c77288fea79cc8c0880a2ee685dddc94786e5895` |
| `trailmate-cardputer-zero-fbdev` | `66b8c543a4c851255786a831b1b523390e90db494228d4dbdbb8e8b83a70f533` |

The ordinary pi-user launcher runs the installed program with a matching hash,
reaches `[BOOT][UI] ready waking=0`, and exits 0 after ten seconds. User state,
desktop entry, launcher, display configuration and retained resources remain
in place. [Dev9 deployment evidence](linux-aprs-dev9-deployment-evidence.json)
records this limited qualification. Stable native radio operation, physical
handoff and full feature acceptance remain open.

## Previous dev8 qualification record

Dev8 includes the LE-only discovery initialization and recovery correction,
the bounded cold-GATT discovery budget, native call/maintenance resource holds,
transactional APRS settings reset and remaining shared phone-BLE cleanup.
Both complete ARM64 frontends link successfully. Private-bus lifecycle tests
and an ordinary-user real-controller LE-only scan pass. The diagnostic BlueZ
build and kernel module used in radio experiments are not installed with this
package; the system daemon/module remain stock.

The current compatibility artifact is
`/home/pi/trailmate-aprs-integration/trailmate_1.2.4+aprs.20261202.8_arm64.deb`,
SHA256 `c800095280549f454fc888ed9ab3096364f8158dba791862a7252fc82ba36aa9`.
It retains the previous package's resources and dependencies. Dpkg dry-run,
installation and verification pass. The old-file audit finds exactly the two
application executables changed, with no original resource missing or altered.

The fresh root-protected backup is
`/var/backups/trailmate-cardputer-zero/aprs-20261202-before-dev8`. Its verified
1,340,119,040-byte archive includes current user state, overwritten binaries,
package information and deployment metadata. The retained dev7 package is
hash-verified as a rollback artifact; no rollback rehearsal is claimed.

| Current executable | SHA256 |
| --- | --- |
| `trailmate-cardputer-zero` | `122243eaf5d0bc4a35fa0c72d2d920d0984f95fbb39b4ee284f19d9bf329df12` |
| `trailmate-cardputer-zero-fbdev` | `96da78cb824c3ffe70d9d1033a338f7ea933664d1c0b33fcf16a16720201f544` |

The desktop entry and launcher are preserved. Running the normal installed
launcher as pi against the listening `wayland-1` compositor uses normal user
state, reaches `[BOOT][UI] ready waking=0`, and exits 0 after ten seconds. The
running executable hash matches the manifest. See
[dev8 deployment evidence](linux-aprs-dev8-deployment-evidence.json).
This qualifies installed-path startup; physical APPLaunch handoff, keyboard/LCD,
stable production radio operation and full feature acceptance remain open.
The one successful guarded native RF receive is documented separately in
[native RX evidence](uvk10pro-native-rx-evidence.json).

## Previous dev7 qualification record

Dev7 introduced stable map-entity button assignment and the revised symbol-browser
Back/Menu footer. The shared popup contains pagination, table selection and
assigned-only filtering. Native key-event regression verifies M, Backspace,
focus restoration and direction-key/Enter table selection. Dev6 remains on the
device as the immediate rollback package.

Dev7 passed package build, dpkg installation and verification, installed-launcher
execution/hash checks, UI-ready logging and normal exit. The retained-resource
audit reports four expected changed old files and no missing old files. The
normal launcher ran as pi with normal user state; private test fixtures were
not copied into that state. Native-controller BLE and physical APPLaunch/key
acceptance remain unqualified.

Dev5 added the verified map-marker keyboard-focus fix and removed the retired
Linux phone GATT stack from the application build. Its source snapshot also
includes ESP/nRF52 phone-service retirement; no MCU firmware is installed by
this Linux package. Dev6 adds failed-disconnect device-state cleanup and APRS
overlay teardown before display destruction. The dev5 artifact remains available
for rollback. Installed dev5 passed `dpkg --verify`, manifest hash checks and the
installed-launcher UI-ready/normal-exit smoke. Retained TMAP resources passed
the old-package resource audit without missing or unexpected changed files.

Dev4 adds explicit stale-GNSS rejection for beacon transmission and clears old
motion/altitude evidence on coordinate-only updates. The core regressions and
Linux runtime tests passed before packaging. The prior dev3 package is retained
on the device as a rollback artifact. Dev4's installed launcher smoke reached
UI ready, matched the new binary hash and exited 0; `dpkg --verify trailmate`
also passed without mismatches.

The existing package is named `trailmate` and conflicts with the canonical CPack
name `trailmate-cardputer-zero`. Its old payload also includes TMAP producer
resources absent from this cross-build's packaging configuration. The device
compatibility package therefore retains those installed resources and original
dependencies, while using the current application payload and existing package
identity. A dry-run passed before installation. Old-package MD5 verification
afterward found no missing files and no unexpected resource changes.

The compatibility artifact is on the device at
`/home/pi/trailmate-aprs-integration/trailmate_1.2.4+aprs.20261201.7_arm64.deb`.
Its SHA256 is
`994079cec0c199595911fe32adcb5114bf67cab858517017fa7ac7168bb39fe9`.
The original CPack artifact has a different package identity and must not be
substituted for this compatibility artifact on this installation.

## Backup and installed evidence

The root-protected backup directory is
`/var/backups/trailmate-cardputer-zero/aprs-20261201-before-dev3`.
It contains a pre-install archive of overwritten files and the complete
`/home/pi/.trailmate_cardputer_zero` tree, including map/user data, plus the
original dpkg information files. Archive enumeration checked the expected
entries before installation. No boot configuration or display rotation setting
was changed. The backup has not been restored as a rollback rehearsal.

The desktop entry remains
`/usr/share/APPLaunch/applications/trailmate.desktop`, launching
`/usr/lib/trailmate-cardputer-zero/trailmate-cardputer-zero-applaunch`.
Installed hashes match the build manifest:

| File | SHA256 |
| --- | --- |
| `trailmate-cardputer-zero` | `820c12c3dcc81b5e265384e52422ee77f918c0ab1093e0b0a4ce73e30ac122e9` |
| `trailmate-cardputer-zero-fbdev` | `3c0cf905a75d1c89f3483be1db64c55dc2a32d7a15bedb769cd25fcf248d782e` |
| `trailmate-cardputer-zero-applaunch` | `f92b3b10d57e43dbdf61d48ad87f57b2c01e5716ecd8c0603c2c34f227a98d9b` |

Dev6 package SHA256 is
`92eb668ef7e7347b323d9e01dc0549e4c4c8d0e2ca1bcced90902c1f188c82c8`.
Installation, `dpkg --verify`, running executable hash verification, normal
launcher exit and the retained-resource audit passed. The audit reports four
expected old files changed and no old files missing. The initial non-root
packaging attempt failed on temporary-directory permissions; it was terminal
before the successful root-owned packaging attempt and no failed artifact was
installed.

The device has `/usr/share/trailmate/build-manifest.json`,
`aprs-package-receipt.json` and `aprs-deployment.json`. These record the source
snapshot, package provenance, backup and limited acceptance. The working tree
continues to evolve; future builds need a new manifest and artifact version.

## Installed launcher smoke

The installed launcher ran as pi against the active `wayland-1` compositor,
using normal user state and a ten-second auto-exit. Its `/proc/PID/exe` path and
hash matched the manifest, the UI reached ready, and the process exited 0.
The first attempt against `wayland-0` failed because that socket was stale;
`ss` confirmed that only `wayland-1` was listening before the successful retry.
No compositor or display settings were modified.

This proves installed-path startup, not physical APPLaunch handoff, keyboard/LCD
acceptance, Bluetooth interoperability or full feature acceptance. The real
Pi-to-K10 connection still fails before GATT with HCI `0x3e`. USB/HostLink and
the remaining old-phone cleanup also need their own regressions.
