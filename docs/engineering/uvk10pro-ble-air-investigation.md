# UV-K10 Pro BLE establishment: APP and air-interface investigation

Status: Wi-Fi/Bluetooth coexistence is a reproduced cause of the raw-HCI
establishment failure; production BlueZ acceptance remains open. These are
diagnostic observations, not product
Bluetooth acceptance. Native air captures are receive-only. The separate Direct
Test Mode controls below use finite 2.4 GHz SDR test transmissions; they do not
transmit APRS or program K8 settings. Native probes may subscribe
and submit the normal UTC handshake; forwarding is accepted only if its state
and radio response evidence qualify it.

## Official APP connection path

The user-supplied 1.2.0 APK was inspected at both Flutter AOT and native DEX
layers, using the existing aprs-weave analysis artifacts. Relevant locations:

- `v120-compact/core/link/flutter_ble_radio_transport.dart`: transport connect
  at `0x482CA4`, SDK connect closure at `0x4909A4`, MTU negotiation at
  `0x483A08`, priority request at `0x483A34`, subscription at `0x483A90`.
- `v120-decompiled/asm/flutter_blue_plus/flutter_blue_plus.dart`: SDK connect
  defaults to autoConnect false and MTU 1024; its requestMtu precedes return to
  the transport's service discovery. This is the requested SDK value, not a
  measurement of the MTU Android actually puts on air.
- `v120-decompiled/objs.txt`: priority enum `a54391` is named high.
- APK native class `m2.d`, method `a(String, boolean)`, instruction address
  `0x269FCE`: calls the four-argument Android connectGatt overload, with
  transport value 2 (LE). The native plugin also exposes generic bond/PHY
  commands; their existence does not establish that this transport invokes them.

Native extraction is staged in `.codex-build/k10-native-ble`. AOT artifacts
remain under the sibling project's `build/k10pro-analysis`. No claim is made
that the radio MCU BIN contains the separate BLE module's Link Layer firmware.

## SDR acquisition and decoder

Pluto serial `104400b83991001212002600b4de64d170` was verified idle before use.
Primary advertising channels 37/38/39 were received at 2402/2426/2480 MHz with
2.4 MS/s complex int16 sampling. The temporary decoder implements LE 1M GFSK
discrimination, advertising access-address detection, channel dewhitening and
CRC24. Synthetic timing/frequency-offset cases pass; real CRC-valid packets
independently establish a working receive/decode path.

The first three-second channel-37 capture yielded 764 CRC-valid packets, 76
related to the target address. ADV_IND is public-address advertising, and a
SCAN_RSP carries `UV-K10Pro-1650`. Later twenty-second captures yielded thousands
of CRC-valid packets on each primary channel. Thus this is actual air decoding,
not just a spectrum-energy observation.

Key local artifacts are `.codex-build/ble-air-37-1`, `ble-pi15-37-2`,
`ble-pi15-38-1`, `ble-pi15-39-1`, and the `ble-windows-*-g55-1` captures.
The decoder and acquisition harnesses are diagnostic-only under `.codex-build`.

One rejected channel-37 CONNECT_IND candidate contains the Pi and target
addresses. Its CRC does not pass. The recorded Pi signal has low ADC amplitude;
refined timing and a single-bit repair check did not produce a validated frame.
Its other fields must not be treated as transmitted ground truth or evidence
that the Pi emits a bad CRC. Windows air controls completed usable GATT
connections, but the CRC-valid CONNECT_IND packets in those early captures belong to
other advertisers. Those packets are not target positive controls.

## Controlled HCI observations

The single Pi controller is exclusively owned during each raw-HCI test; no
other devices may be connected. Its original powered/privacy state is checked
and restored. The raw harness requires the controller itself to observe target
connectable advertising before attempting connection.

| Case | Verified result |
| --- | --- |
| 15 ms interval, latency 0, 9.6 s supervision timeout, old HCI submenu harness | Connection completion followed by 0x3e after approximately 111–115 ms; algorithm #1 |
| `early-att-scanned-baseline-1` | Target seen by controller; no ATT; 0x3e after 104.8 ms |
| `early-att-scanned-injected-1` | Target seen; MTU 247 request submitted 73.5 us after completion; no MTU response; 0x3e after 107.9 ms |
| `channel-map-low2-2` | Host classification accepted; actual map read as `0300000000`; MTU request submitted; no response; 0x3e after 107.2 ms |

All these cases omit host LE Read Remote Used Features. Early ATT submission
alone therefore does not fix this tested failure; host submission is not proof
that the controller transmitted that ATT PDU over the air. The early failure is
consistent with the initial establishment window, rather than expiration of
the configured 9.6-second supervision timeout. See Bluetooth Core Vol 6 Part B
4.5.2 for the six-event establishment rule.

Other attempts had no connection-complete event or no target observation;
they are inconclusive and are not counted as another 0x3e reproduction.

## Qualified constrained data-channel capture

The actual two-channel map makes data channels 0/1 (2404/2406 MHz) and primary
channel 37 capturable together. A 6 MS/s, 6 MHz-bandwidth acquisition centered
at 2404 MHz is implemented. Its channel-37 branch decodes real target packets.
The first network-streamed trials did not qualify the initial exchange. A
subsequent acquisition recorded directly into Pluto RAM with 2,097,152-complex-
sample DMA blocks. The downloaded 192,000,000-byte IQ file has SHA-256
`1f7e04e72739b7071f9c1af65cfa860c269a32ef7b28fb6c5bd16995773bbacd`.
Artifacts are under `.codex-build/ble-low2-local-1`; the paired Pi test is
`channel-map-local-3`.

A CRC-valid CONNECT_IND identifies both the Pi and target public addresses.
Its data access address is `0x506563ec`, CRC initializer `0x274727`, window
size 3.75 ms, window offset 1.25 ms, interval 15 ms, latency zero, supervision
timeout 9.6 seconds, channel map `0300000000`, and hop increment 6. The header
is `0x25`, with ChSel set. The target ADV_IND has ChSel clear. Core Vol 6 Part B
2.3.3.1 permits the initiator to set either value when it supports CSA #2 and
the advertiser does not; this is not evidence of a standards violation.

Six CRC-valid data-channel-0 PDUs follow, at sample-relative access-address
times 2209677.0, 2224678.0, 2239678.5, 2254678.5, 2269678.0 and 2284678.0 us.
Each has PDU bytes `03060c0b31011023`: LL_VERSION_IND, version 5.2, company
0x0131, subversion 0x2310. SN and NESN remain zero. No CRC-valid peer response
was decoded on either permitted data channel. All six packets and the
CONNECT_IND lie within one DMA block, so this initial-exchange observation
does not depend on continuity between buffers or network streaming.

Target advertising resumes approximately 23 ms after the connection request.
This suggests the target did not enter or maintain the expected connection;
it does not establish why. Missing decoded responses do not exclude weak or
malformed RF responses. A successful Windows control pauses target advertising
during its connection; its qualified CONNECT_IND is described below.
The Pi HCI test still fails with 0x3e after 108.4 ms; its early ATT submission
does not appear among the decoded initial packets.

Narrow-band power inspection of all six expected response windows found power
between -1.22 and +1.00 dB relative to nearby background on channel 0; the Pi
packets are approximately 19–21 dB above that background. Channel 1 response
windows also remain near background. This is no visible response at the
captured sensitivity, not a proof of absolute RF silence.

### Successful Windows connection request

The same RAM acquisition method now also yields a CRC-valid target Windows
CONNECT_IND (`.codex-build/ble-windows-local-1`). IQ SHA-256 is
`278d6cbf0c856cffdf2c794decd36210c0b5fa83ce142fdee4d369900a7738fa`.
The request uses public initiator `90:09:DF:83:95:A4`, header `0x25`, access
address `0xc628974c`, CRC initializer `0xaf0f26`, window size 1.25 ms, window
offset 40 ms, interval 60 ms, latency zero, supervision timeout 9.6 seconds,
map `ffffffff1f`, hop 13 and SCA 1. The independent Windows GATT receipt verifies
the radio service and three connected samples; the latter two report 60 ms.
No application commands, NVM writes or APRS transmit commands were sent.

ChSel=1 is therefore present in a successful request to this same radio and
cannot alone explain its rejection of the Pi request. A subsequent Pi-only
60 ms interval test still fails with 0x3e after 437.7 ms and no MTU response
(`profile-interval-60ms-1`). The longer time is consistent with the changed
establishment-event spacing, not a successful connection. A separate
connection-event-length hint of one also fails after 100.3 ms. These HCI-only
comparisons do not establish which window parameters the controller put on air.

## Wi-Fi isolation comparison: inconclusive

Pi Wi-Fi is at 2447 MHz. A short rfkill isolation trial used an independent
35-second unblock watchdog. The local btmgmt info preflight timed out while
Wi-Fi was blocked, so no HCI establishment test ran. This is not a positive or
negative connection result. Wi-Fi was restored after approximately eleven
seconds and the watchdog terminated. Logs
are under `wifi-off-raw-1` on the Pi. Kernel logs inspected for that window did
not identify a specific cause. This observation does not prove that coexistence
causes the normal 0x3e failure.

A later isolated reproducer found the preflight timeout is a harness issue:
btmgmt hangs with stdin at EOF, while keeping its stdin pipe open succeeds.
Direct management Read Info replies arrive in approximately 0.2 ms. The raw
HCI harness now keeps the CLI stdin pipe open. The earlier timeout must not
be attributed to a controller hang or Wi-Fi isolation failure.

Disabling the channel-selection-algorithm event in the LE event mask also
failed to establish a usable link (`profile-no-csa-event-1`, 109.5 ms, reason
0x3e). This changes event reporting, not necessarily the transmitted ChSel bit;
no air capture qualifies a changed bit for this test. Power and settings were
restored.

## Volatile coexistence A/B/A: usable ATT established

With the corrected harness, `wifi-off-native-map-1` establishes ATT MTU 247 and
remains connected until the 12-second observation ends. The actual map is
`ffffffff1f`. `wifi-off-low2-map-2` also establishes MTU 247 and remains connected
with map `0300000000`. Both trials restore WLAN rfkill to its original zero and
finish their independent recovery watchdog. This rules out reduced-map handling
alone as the explanation for the observed failure.

The running BCM43439 Wi-Fi firmware reports `btc_mode=0` through its vendor
GET_VAR interface. Its board-specific NVRAM symlink resolves to
`cypress/cyfmac43439-sdio.txt`, SHA-256
`d677deb9a3a39a6cc8f932d6a7c7c32971fa9878ad845c5d92d60c9768afe0e8`,
which also explicitly sets `btc_mode=0`. Infineon's
[btc_mode documentation](https://community.infineon.com/t5/Knowledge-Base-Articles/Using-btc-mode-for-BT-coexistence/ta-p/680099)
identifies this as disabled coexistence and documents runtime WL configuration.
The Linux brcmfmac vendor DCMD path permits the same GET_VAR/SET_VAR operation;
no firmware file or RF calibration parameter is changed in these tests.

| Trial | WLAN | Runtime btc_mode | Actual map | Result |
| --- | --- | --- | --- | --- |
| `coex-mode1-wifi-on-1/trial` | Associated, 2447 MHz | 1, read back before and after | `ff7f00f81f` | MTU 247; connected through 12 seconds |
| `coex-mode0-reversal-1` | Associated, 2447 MHz | Restored 0 | `ff7f00f81f` | No MTU response; 0x3e after 109.1 ms |

An independent 45-second rollback watchdog guards the volatile mode change;
the main path restores and verifies mode zero, then terminates its own watchdog.
The same map succeeds with coexistence enabled and fails again after rollback.
This is causal evidence for the coexistence configuration, not merely a
correlation between failure and a reduced channel map. Exact antenna-switch
timing or RF power loss has not been measured.

The first production-runtime probe with mode 1 still fails before handshake
with BlueZ `le-connection-abort-by-local` (`coex-mode1-bluez-probe-1`). Raw-HCI
success therefore does not yet qualify service discovery or APRS forwarding.
A second probe adds an HCI trace to distinguish this remaining path.

### Remaining feature-procedure ordering failure

The second BlueZ trace shows a 48.75 ms connection interval and LE Read Remote
Used Features shortly after connection completion, followed by 0x3e. A raw-HCI
comparison at the same 48.75 ms interval, with mode 1 and no host feature request,
negotiates MTU 247 and remains connected (`coex-mode1-48p75ms-1`). Adding the
immediate host feature request reproduces failure after 384.5 ms and no MTU
response (`coex-mode1-remote-features-1`). The harness exit code alone does not
denote a connected link; these conclusions use its recorded events and MTU.

Deferring the feature request until the MTU response succeeds: the controller
reports remote features `2100000000000000`, status zero, and remains connected
(`coex-mode1-deferred-features-1`). This rejects the hypothesis that the radio
cannot answer the feature procedure at all. Configuring a 150 ms delay with no
ATT MTU request also returns status zero and features
`2100000000000000`, with the link connected through the observation
(`coex-mode1-delay150-no-mtu-1`). ATT is therefore not a prerequisite in this
comparison. Timestamp inspection shows the actual request delay is 201.65 ms
because of receive-loop polling; this does not prove that an exact 150 ms delay
works. These comparisons retain Wi-Fi association and restore
the original runtime coexistence mode after each trial.

### BlueZ reaches GATT; sustained discovery remains open

Changing debugfs default intervals alone does not change the target's actual
request: `coex-mode1-bluez-fast-1` still requests 30–50 ms. It is not evidence
that a 7.5 ms request fails. A subsequent single-peer management Load Connection
Parameters command does produce a verified 7.5 ms HCI request, with 9.6-second
supervision (`coex-mode1-bluez-peer-fast-1`). Remote feature reading succeeds,
MTU 247 is negotiated, and the radio's FF12 service is enumerated. The production
probe then times out during characteristic discovery, so no handshake is claimed.

The independent Bleak control `coex-mode1-bluez-gatt-1` also reaches MTU exchange,
but subsequently loses the link with connection timeout 0x08 during discovery.
This rejects an explanation based solely on the production adapter's discovery
deadline. An associated data-length change to 251 octets is only a temporal
observation. Reducing the suggested default TX length to 27 octets is read back
and tested in `coex-mode1-bluez-short-data-1`; that trial still ends with 0x08
after several valid characteristic responses. It does not establish DLE as a
sufficient explanation or disabling it as a fix.

Each peer-parameter trial restores the previously observed effective values
(24–40 interval units, latency zero, supervision 42 units). No stored radio
connection-parameter section existed in BlueZ before these trials. The volatile
management entry is not presented as an unchanged kernel entry allocation.
The short-length trial also verifies restoration of 251 octets/2120 us. Later
longer GATT controls use a 90-second independent rollback watchdog.

### Cold discovery budget and initialized-coexistence controls

The WLAN-off GATT trace `wifi-off-bluez-gatt-2` completes service, characteristic
and descriptor enumeration. Its Python receipt initially failed to serialize a
deprecated Bleak connection-state wrapper; that script error is not a radio
connection-failure result. The independent HCI trace retains the valid exchanges.
The helper now converts that state explicitly to bool.

The production adapter previously reused its original 15-second connection
deadline during discovery, while the BlueZ backend allowed only ten seconds for
resolution. Real cold enumeration exceeds that. The adapter now starts a
separate 35-second discovery budget and the backend allows 30 seconds. A new
regression covers late connection completion, stale completions, exact expiry
and 32-bit clock wrap. It does not relax handshake validation. Windows native
tests and the ARM64 application/probe builds pass.

`wifi-off-native-probe-2` with these budgets enumerates the radio, subscribes to
FFF3 and writes the 36-byte 0x02BC request to FFF2, but receives no handshake
notification before link timeout 0x08. A subsequent Windows control immediately
receives 0x02BD for firmware 8.01.49 and accepts forwarding; it also writes the
handshake as one value. This rejects a simple explanation based on the radio
being stuck or requiring all handshake writes to be split into 20-byte chunks.

Mode 2 (preemptive coexistence) also fails sustained BlueZ discovery in
`coex-mode2-bluez-gatt-1`; it is not a validated improvement.

Two guarded boot trials replace only the CM0 board-specific NVRAM symlink with
the original content plus `btc_mode=1`. The trial SHA-256 is
`ed3489d71dabe6d145543866072e20868fc5f995887a7d88f3bab2659226745b`.
The generic firmware asset and calibration values remain intact. The first
120-second guard expires before a native test is completed; it proves neither
Bluetooth success nor failure. The second uses a 300-second guard and an
automatic startup probe after qualified UTC/WLAN. Its receipt confirms
initialized mode 1 and associated WLAN, but the native probe still times out in
discovery (`coex-boot-trial-2-native`). It does not acknowledge the trial.

The automatic rollback has been exercised: the original symlink is restored,
the device reboots, and the timer is disabled. Postflight verifies that original
link and powered Bluetooth. No initialized-coexistence configuration is left
promoted. The disabled diagnostic units and root-owned trial receipts remain
available for audit; no radio firmware or NVM programming is involved.

## Remaining discriminating evidence

The vendor Type-1YN patch is also retested together with verified runtime
coexistence mode 1 (`murata-coex-comparison-2`). A UART driver unbind/rebind
reloads it without a full host reboot. The native probe still fails the early
remote-feature procedure with 0x3e. The original patch is restored and reloaded,
its SHA-256 is verified, and the owned watchdog finishes. The earlier case-1
attempt stopped at a BlueZ controller-publication race before a radio test;
it is not counted as a failed patch/coexistence comparison.

The two portable K10 tests also execute successfully as real ARM64 binaries on
the target after the discovery-budget change. A missing explicit `<algorithm>`
include in the older protocol test was exposed by Clang and corrected.

An explicit GitNexus query for the kernel feature-procedure function returns
UNKNOWN/not indexed, not zero risk. Kernel compatibility work therefore needs
its own call/lifetime review and a reversible diagnostic deployment.

### Private kernel diagnostic artifact

Upstream Linux tag `v6.18.39`, commit
`f89c296854b755a66657065c35b05406fc18264d`, is staged under the ignored diagnostic
directory. A 35-line private patch adds a disabled-by-default module parameter
`trailmate_k10_feature_delay_ms`. When explicitly enabled, it delays the remote
feature request only for controller manufacturer 305, an outgoing public-address
connection, and the exact bench peer C0:00:00:00:11:53. It clamps the delay to
500 ms. The selected connection is referenced before releasing the device mutex
and checked again after waiting. This deliberately pauses the host receive
worker for a controlled single-peer experiment; it is not a production
scheduling implementation or a generic radio quirk.

The local review artifact is `.codex-build/k10-feature-delay-diagnostic.patch`,
SHA-256 `5934707a1cb49906f55007492dadf8daef1827bc776a0aeaba2362e03826bcb1`.
The complete single-worker module build on the Pi exits zero at
`k10-kernel-bt-build-1/exit.txt`. It uses the installed matching Raspberry Pi
headers and Module.symvers; the source tag is upstream, not a claim that the
complete Raspberry Pi kernel source has been reproduced.

`k10-kernel-bt-build-1/abi-check.json` compares the built module with the target
symbol table: 92 expected/actual exports, no missing/extra/mismatched exports,
and matching vermagic `6.18.39+rpt-rpi-v8 SMP preempt mod_unload modversions
aarch64`. The diagnostic parameter is present. These checks pass; they do not
prove runtime correctness or Bluetooth interoperability.

The temporary private build swap is deactivated after the build; no fstab change
is made. Subsequent in-memory module trials are recorded below. No system
module file or boot configuration is replaced.

### Temporary kernel runtime trials

The module is loaded only from its private build path. The trial masks/stops
the Bluetooth service, removes the unused Bluetooth stack without force, loads
the verified module, and restores the original stack afterward. A separate
240-second watchdog attempts restoration and otherwise reboots into stock code.
The kernel panic reboot delay is temporarily set to ten seconds and restored
to its original zero. No diagnostic module is installed for the next boot.

The first attempted A/B sequence (`k10-kernel-module-trial-1`) is not a valid
150 ms comparison: the zero-delay probe stops after twelve seconds while still
resolving services, and its physical connection outlives local shutdown. The
following probe produces no fresh CONNECT request or delay-branch log. Case 2
stops at an asynchronous power-on Busy state before a radio test. Case 3 completes
the baseline probe, but a subsequent power cycle fails HCI Reset; its delayed
case never starts. These attempts are not counted as failures of the delay
hypothesis. All restore stock state.

Fresh single-case tests provide qualified observations:

| Private trial | Qualified change | Result |
| --- | --- | --- |
| `k10-kernel-module-trial-4` | Exact 150 ms delay branch logged by the kernel; coexistence 1 | Remote-feature request still fails with 0x3e; no handshake |
| `k10-kernel-module-trial-5` | Fresh 250 ms delay, exceeding the measured successful raw-HCI delay | Reaches MTU 517/247 exchange, then timeout 0x08 before handshake |
| `k10-kernel-module-trial-6` | Same 250 ms setup, only BlueZ's MTU request changed to 247 | Trace verifies MTU 247/247; still times out with 0x08 during discovery |

Case 6 uses an owned `/run` configuration copy and systemd drop-in, preserving
the system's main.conf and unit file. Its restore path removes only the owned,
hash-verified override before restarting the stock service. Restored ExecStart
is `/usr/libexec/bluetooth/bluetoothd` without the test configuration. Each
qualified trial records `stock_restored=true` and a finished watchdog.

An observer permits an SDR APRS burst only while the native probe is alive,
the diagnostic parameter matches, and the latest radio state has accepted
firmware 8.01.49 and reached forwarding/receiving. None of these trials reaches
that gate, so no RF transmission is triggered. Fixed feature delay and matching
the requested MTU do not yet provide a sustained native session.

### Qualified native data-channel ACK evidence

The engineering probe now has an optional receive-only connection gate. It
waits for its scan to quiesce, writes a ready marker, and requires an explicit
sampler release before connection. Transmit content, automatic reconnect and
other probe scenarios are rejected when this gate is selected. The ARM64 probe
build and its gate/TX rejection check pass. This is an engineering-tool option,
not a product UI or a new backend policy.

`k10-kernel-module-trial-7` combines the existing controlled 250 ms/MTU-247
settings with a two-channel map for observability. The gate is released only
after Pluto confirms RAM acquisition has started. The 192,000,000-byte local IQ
file has SHA-256
`7a817b6bd485e42bf72d38c613546b0be4c56a3462e42f0e13c69efa1cf95f03`.
Sample rate is 6 MS/s, RX LO 2404 MHz, duration eight sample-seconds, and DMA
blocks contain 2,097,152 complex samples. IQ is not streamed over the network
during the trial. It is downloaded and hash-verified before the owned remote
IQ file is removed. HCI text and btsnoop are preserved alongside the IQ locally.

A CRC-valid target CONNECT_IND identifies the Pi public address, access address
`0xaf9abd52`, CRC initializer `0x63d4ef`, interval 48.75 ms, latency zero,
supervision 9.6 seconds, channel map `0300000000`, and hop 15. Decoding both data
channels using that independently recovered setup yields 232 CRC-valid PDUs,
including LL version/features/length procedures and early ATT discovery traffic.
It does not cover every later packet in the 45-second probe.

The small reviewable record is
[native BLE air evidence](uvk10pro-native-ble-air-evidence.json). Two examples
are entirely within one contiguous DMA block:

| Central AA start (sample us) | Peer AA start | Peer PDU | Next central PDU |
| --- | --- | --- | --- |
| 1626986.333 | 1627264.333 | `0500` | `03060c0b31011023` |
| 1675735.333 | 1676013.333 | `1500` | `03060c0b31011023` |

The central packet is LL_VERSION_IND with SN=0/NESN=0. The peer ACK has NESN=1,
acknowledging that packet, but the next central packet repeats SN=0/NESN=0.
Estimated inter-frame spacing is approximately 150 us. Thus a timely,
CRC-valid peer response is visible over the air while the central has not
accepted its acknowledgment. This is evidence of a Link Layer receive/acceptance
problem preceding host APRS parsing; it is not merely a missing notification
handler. It does not by itself identify the RF/controller rejection mechanism.

The peer LL_VERSION_IND is `0c0604050802`: version field 0x06, company 0x0504,
subversion 0x0208. Bluetooth SIG's
[Assigned Numbers](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Assigned_Numbers/out/en/index-en.html)
assigns that company identifier to PHYPLUS Inc. The exact chip model is not
established by this packet.

A separate fit to decoded known GFSK bits estimates a median relative carrier
separation of approximately 247 kHz between the two transmitters in this same
capture (Pi about +21 kHz and peer about -225 kHz relative to the SDR reference).
Advertising-packet fitting also finds the peer offset substantially below the
Pi's. These are model-based relative measurements without an externally
calibrated absolute RF reference; they do not establish transmitter compliance,
a defective crystal, or frequency offset as the sole cause. The next useful
controls should test this RF acquisition hypothesis rather than assume that a
host-side delay or MTU setting has solved it.

The native probe reaches the handshake write but receives no accepted firmware
response and does not enable forwarding. No APRS RF burst is triggered. Stock
module, daemon command/configuration, panic setting and Bluetooth idle state are
verified restored; Pluto returns to its saved sleep/LO/buffer state. UART
runtime-PM observations remain read-only evidence (child unsupported, parent
active), not a demonstrated cause.

### WLAN-off air control

`k10-kernel-module-trial-8` repeats the gated two-channel capture with the same
250 ms/MTU-247 settings. A local sidecar waits for sampler readiness, verifies
WLAN rfkill is blocked, and only then releases the native connection. Parent
cleanup and the independent watchdog restore WLAN. The recorded block marker
is verified true, the final soft state is zero, and stock restoration completes.

The second 192,000,000-byte IQ file has SHA-256
`978fad50971022c14a2a422fdfe23ec848e12417544d5149a1f49a2b1b16f952`.
Its independently qualified CONNECT_IND supplies the connection access address
and CRC initializer; both data channels yield 158 CRC-valid PDUs. The shorter
post-connection sampling window is not equated with the first capture's duration.
The probe again reaches the handshake write without an accepted response.

[Paired air observations](uvk10pro-native-ble-air-comparison.json) retain selected
same-DMA triples. The WLAN-on recording contains two visible peer ACKs followed
by repeated central version packets, and one followed by an advanced central
sequence number. The WLAN-off recording contains one of each. These selected
examples are not a total loss rate. Both conditions exhibit an ACK acceptance
failure; stopping WLAN transmission alone does not eliminate it.

Relative packet-frequency fits are approximately 246.7 kHz with WLAN associated
and 246.5 kHz with WLAN blocked. The similar separation is an RF-acquisition
lead, not proof of the sole cause. A useful next control is a standard receiver
test with a known generated waveform and controlled frequency offset, requiring
a positive zero-offset packet-count control before interpreting shifted cases.

Public read-only Windows control still completes GATT reads. FFF1 returns the
20-byte placeholder `0102030405060708000000000000000000000000`; PnP ID returns
`02040500001001`. No module-calibration API is established by those values.
The supplied three APK inventories contain no separately named firmware or
calibration image beyond Flutter's AssetManifest.bin; this inventory is not
proof that executable code contains no update path.

A cross-check computes average instantaneous phase rate over the identical
last six preamble and 32 access-address symbols in each direction, without
fitting a GFSK pulse model. The relative median differences are about 253 kHz
(WLAN on) and 252 kHz (WLAN off), consistent in scale with the 247 kHz fit.
Absolute sync-window means contain bit-pattern imbalance and boundary effects
and are not reported as calibrated carrier measurements. The
[paired artifact](uvk10pro-native-ble-air-comparison.json) retains both methods.

Qualify sustained GATT discovery with WLAN still associated, then the production
handshake and forwarding request. Compare further coexistence scheduling changes
with the proven mode-1 controls before persisting a platform configuration.
The constrained-channel experiment remains an observation technique, not a
product workaround. No APRS framing change follows from these HCI findings.

Acquisition harnesses restore RX/TX LO powerdown, rates, bandwidth, gain and
sleep state. Final device checks confirm Wi-Fi unblocked, Pi Bluetooth powered,
no discovery/connection, and no owned capture/client/watchdog process running.

### Controlled receiver frequency-offset test

[Raw DTM evidence](uvk10pro-ble-dtm-evidence.json) joins twelve controller
receipts with their SDR transmission receipts and IQ hashes. Each qualified case
uses the stock kernel module, coexistence mode 1, standard LE 1M Receiver Test
at 2404 MHz, 100 PRBS9 packets at 625 us intervals, and the same SDR gain setting
of -10 dB. The waveform uses no whitening, access address 0x71764129 and CRC
initializer 0x555555, following the Bluetooth Core Direct Test Mode format.
The packet format and PRBS9 control follow the
[Bluetooth Core DTM specification](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-60/out/en/low-energy-controller/direct-test-mode.html).
This is an over-the-air diagnostic, not a calibrated conducted receiver test.

| Payload bytes | Digital offset | Packets received / 100 |
| --- | --- | --- |
| 37 | 0 kHz, initial | 97 |
| 37 | -125 kHz | 87 |
| 37 | -225 kHz | 5 |
| 37 | +125 kHz | 100 |
| 37 | 0 kHz, repeat | 97 |
| 37 | -225 kHz, repeat | 7 |
| 37 | +225 kHz | 92 |
| 37 | 0 kHz, final | 98 |
| 27 | 0 kHz | 98 |
| 27 | -225 kHz | 8 |
| 8 | 0 kHz | 100 |
| 8 | -225 kHz | 38 |

Changing the generated carrier offset while keeping the qualified test
settings matched sharply reduces this controller's packet acceptance for a
negative offset. Repeated zero-offset controls remain high. This supports an
RF acquisition contribution consistent with the native radio's measured
negative carrier offset. It does not prove an absolute oscillator error or
exclude additional causes. Shorter packets improve the shifted result but do
not establish a reliable connection or a working APRS notification path.

Two initial harness bring-up cases are excluded: the first parser incorrectly
included the HCI parameter echo in the command-completion bytes and triggered
no SDR transmission; a manual Test End confirmed zero packets. The corrected
parser's first RF case used a different pattern and gain and also returned
zero. It is not part of the controlled offset comparison. All twelve qualified
cases confirm Test End, controller/coexistence restoration, watchdog completion,
completed finite TX buffer submission, no TX restoration errors and TX LO
powerdown afterward. DTM packet counts are not 0x02E1 APRS evidence.

### Small-MTU setup failure

Trial 9 requested LE ATT MTU 23 with a fast connection interval. It never
reached a valid radio test: BlueZ failed to register the adapter after
`setsockopt(L2CAP_OPTIONS): Invalid argument (22)`. Stock daemon configuration,
kernel module and volatile settings were restored.

Source inspection identifies a separate setup defect: BlueZ 5.82
`btd_gatt_database_new()` unconditionally starts its BR/EDR ATT listener using
`btd_opts.gatt_mtu`. Linux `l2cap_valid_mtu()` requires the BR/EDR minimum of
48, whereas fixed LE ATT permits 23. Setting the shared configuration to 23
therefore makes the BR/EDR listener fail. Selecting LE-only controller mode
does not remove that unconditional listener in this source path.
Relevant primary source is
[BlueZ 5.82 GATT database initialization](https://github.com/bluez/bluez/blob/5.82/src/gatt-database.c)
and [Linux 6.18.39 L2CAP MTU validation](https://github.com/gregkh/linux/blob/v6.18.39/net/bluetooth/l2cap_sock.c).

A private BlueZ diagnostic build clamps only the BR/EDR listener to a minimum
of 48, retaining the configured LE ATT MTU. It has not been installed or
accepted as a product workaround. Native handshake, forwarding and 0x02E1
reception remain open hardware acceptance gates.

### First qualified native receive and MTU control

Trial 10 uses the private BlueZ 5.82 build, MTU 247, coexistence mode 1,
250 ms remote-feature delay, a two-channel classification, and an actual
7.5 ms initial interval with 9600 ms supervision timeout. HCI records MTU
247/247, successful FFF3 subscription, the 0x02BC write, a 64-byte 0x02BD
notification identifying firmware 8.01.49, and the 0x0323 forwarding request
with ATT Write Response. Unlike the preceding slower-interval experiments,
this profile reaches forwarding and receives one real 0x02E1 notification.

The gated finite SDR burst at 430.025 MHz sends
`>TM RX bench BI8TCX 204853` from BI8TCX-15. The native notification contains
the exact matching 42 AX.25 bytes; its K8 CRC and the independently recomputed
generated RF FCS both verify. The radio returns AX.25 without FCS; verification
does not imply that the notification carries those FCS bytes. See
[native RX evidence](uvk10pro-native-rx-evidence.json) for raw notification,
artifact hashes, finite RF transmission receipt and recovery evidence.

This is one successful native internal-controller receive under temporary
diagnostic settings, not normal installed-application or endurance acceptance.
The BR/EDR MTU clamp has no effect at MTU 247. The next comparison restores the
stock daemon while retaining the successful connection parameters, before
removing the remaining constraints separately.

Trial 11 keeps the private daemon and requests ATT MTU 23. Adapter registration
now succeeds, service discovery and subscription complete, and the host splits
the 36-byte handshake across 20-byte writes. HCI nevertheless receives a single
64-byte firmware notification, exceeding the default 23-byte ATT MTU; no
accepted firmware response reaches the adapter, which times out. No APRS RF
burst is triggered for this failed forwarding gate. This profile is not a
usable workaround for the stock radio. Both trials finish with verified
stock restoration and terminated watchdogs.

Trial 12 restores the stock daemon and retains 247/7.5 ms/250 ms/two-channel
settings. It fails during initial link establishment, approximately 54 ms after
the successful HCI connection-complete event, with reason 0x3e. The delayed
remote-feature command occurs only afterward and returns unknown connection
identifier. The actual initial interval is again 7.5 ms. Thus this attempt
does not compare daemon GATT behavior and does not establish that the private
daemon was necessary for trial 10. It also shows that delaying remote-feature
reading does not eliminate every initial establishment failure. Recovery is
verified and no SDR APRS burst is triggered. Further controls must account for
the stochastic link-layer failure rather than attribute a single success to
the daemon replacement.

Trial 13 removes the two-channel host classification with the stock daemon;
the initial interval is still 7.5 ms. It again fails before GATT with 0x3e,
about 53 ms after connection completion. This attempt does not establish a
reliable full-map profile. Stock restoration is verified.

The MTU-23 result requires a qualification: BlueZ's GATT client skips MTU
exchange when configured to the default 23, so trial 11 is not an explicit
MTU-23 exchange test. Trial 14 uses 24 to force the exchange; HCI confirms a
client request of 24 and server reply of 247, followed by completed discovery
and subscription. The first 21-byte handshake write receives no ATT response
before the link times out. The remaining write and firmware notification are
therefore never qualified. This cannot determine whether an explicitly small
negotiated MTU repairs the radio's notification fragmentation. No SDR APRS
burst is triggered; restoration completes.

Trial 15 begins HCI capture before daemon/controller initialization and repeats
the private-daemon MTU-247 profile. This time the target is not discovered and
the connection wait expires without a valid radio establishment comparison.
A separate Windows 12-second scan also observes no target while finding 32
other devices, with no connection or application write. Radio availability
must be restored before interpreting further RF/interoperability attempts.
The Pi returns to the stock daemon/module and terminates its capture/watchdog.

### LE-only discovery correction

Initialization capture also exposes a separate backend issue: unfiltered
`StartDiscovery` interleaves classic BR/EDR Inquiry with LE scanning. The radio
backend now establishes the caller's `Transport=le` discovery filter during
initialization, before accepting scans or reconnect discovery. Filter failure
leaves the backend unready and the same instance can retry. No service UUID
filter is imposed: the measured radio advertisement does not advertise FF12.

The regression first rejects the old binary, which returns successful
initialization without calling the filter. The corrected ARM64 binary passes
filter-failure recovery, powered-controller recovery, complete private-bus
RX, failed-connect/owner-loss recovery, suspension and pending-TX cases.
Owner-loss assertions require the LE filter to be established again.

A bounded scan using the real stock controller under user pi records LE scan
enable and no classic Inquiry commands, with no connection or application GATT
write. Discovery stops on exit. Both complete ARM64 application frontends link
successfully. [Discovery evidence](linux-aprs-le-discovery-evidence.json)
retains receipts and hashes. This removes unnecessary classic discovery; it
does not establish that the measured RF acquisition problem is solved. The
normal installed package is now dev8, with verified startup and retained-resource
auditing; see [deployment evidence](linux-aprs-dev8-deployment-evidence.json).
