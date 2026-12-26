# UV-K10 Pro hardware validation

## 2026-12-02: two discriminating establishment results

Subsequent guarded trial 10 qualifies the first native Linux internal-controller
RF-to-0x02E1 receive: handshake, forwarding request and a matching 42-byte AX.25
test packet all pass with zero reported ingress/capture drops. It uses a private
BlueZ build, temporary 250 ms kernel feature delay, coexistence mode 1,
7.5 ms initial interval, MTU 247 and two-channel classification. All temporary
settings restore afterward. [Native RX evidence](uvk10pro-native-rx-evidence.json)
retains exact bytes and hashes. This supersedes earlier statements that native
handshake has never succeeded; sustained production/default-profile acceptance
remains open. MTU-23 trial 11 receives an oversized 64-byte firmware notification
at HCI but no accepted handshake; it is not a usable radio profile.

Latest evidence: paired native WLAN-on/off SDR captures contain timely,
CRC-valid radio acknowledgments that the central fails to accept. Controlled
stock-controller LE Direct Test Mode tests then reproduce a strong negative
frequency-offset sensitivity: at matched 37-byte PRBS9/100-packet settings,
zero-offset controls receive 97, 97 and 98 packets, while -225 kHz cases receive
5 and 7. These finite 2.4 GHz test bursts are separate from APRS RF tests.
See the [DTM receipts](uvk10pro-ble-dtm-evidence.json) and
[investigation](uvk10pro-ble-air-investigation.md#controlled-receiver-frequency-offset-test).
This supports an RF acquisition contribution, not a complete native-link fix.
Native handshake, forwarding and 0x02E1 acceptance remain open. A subsequent
MTU-23 trial failed during BlueZ adapter setup and is not a valid radio result.

The Cardputer Zero internal controller now establishes a usable ATT link to
the radio in controlled raw-HCI tests. With WLAN still associated on 2447 MHz,
changing only the running Wi-Fi firmware's `btc_mode` from 0 to 1 enables MTU
247 and a 12-second connected observation. Restoring mode 0 reproduces 0x3e
with the same channel map. WLAN-off tests also pass with either the full map
or a two-channel map. These tests restore runtime configuration and use no
NVRAM write or APRS transmit command.

A second ordering issue remains: requesting LE remote features immediately
after connection completion reproduces failure even with coexistence enabled.
Deferring it by 150 ms succeeds without sending ATT first; the returned remote
feature bytes are `2100000000000000`. The production BlueZ path requests these
features early and still fails before APRS handshake. Native service discovery,
forwarding and end-to-end Linux reception are therefore not yet accepted.
See the [air-interface investigation](uvk10pro-ble-air-investigation.md) for
trial paths, IQ hashes, packet fields and the current evidence boundaries.

Subsequent 7.5 ms per-peer controls reach BlueZ GATT discovery. Cold enumeration
also revealed an independent product deadline problem: discovery now gets its
own bounded 35-second adapter budget and 30-second backend budget, with native
Windows and target ARM64 deadline/protocol regressions passing. A WLAN-off
native probe then subscribes and writes 0x02BC but receives no 0x02BD before
the link times out. The immediate Windows handshake/forwarding control passes.
Mode-2 and initialized-mode-1 boot controls do not qualify sustained native
operation. Both guarded boot trials restore the original CM0 firmware-config
symlink automatically; no boot configuration workaround is retained.

## Windows connection-parameter control and advertising gate

A later read-only Windows control reached the FF12 GATT service and read
`BluetoothLEDevice.GetConnectionParameters()`. Samples were 12, 48 and 48
interval units (15, 60 and 60 ms), latency 0, and supervision timeout 960 units
(9600 ms). Units and validity follow the
[Microsoft connection API](https://learn.microsoft.com/en-us/uwp/api/windows.devices.bluetooth.bluetoothledevice.getconnectionparameters)
and its [interval](https://learn.microsoft.com/en-us/uwp/api/windows.devices.bluetooth.bluetoothleconnectionparameters.connectioninterval)
and [timeout](https://learn.microsoft.com/en-us/uwp/api/windows.devices.bluetooth.bluetoothleconnectionparameters.linktimeout)
properties. These are post-connection samples, not an air capture of the
initial CONNECT_IND. No application write, programming command or RF TX was
issued. Evidence is `.codex-build/k10-windows-parameters-1/receipt.json`.

The previously measured Pi HCI user-channel control requested 30–50 ms and
420 ms timeout. A new 15 ms/420 ms trial received successful command status
but no connection-complete event within its six-second observation. It restored
the controller to its original powered/privacy settings and exited. This is
**inconclusive**, not another accepted 0x3e reproduction: subsequent native and
independent bluetoothctl scans did not observe the radio. The independent
12-second scan started successfully and received other device updates. Windows
OS status was separately read without requesting GATT and reported disconnected,
with zero connection parameters. Application-level disconnect alone was not
used as physical-link proof.

The 15 ms/9600 ms comparison was subsequently run after target advertising
returned; it still fails with 0x3e. The expanded
[APP and air-interface investigation](uvk10pro-ble-air-investigation.md) records
real SDR packet decoding, early-ATT and constrained-channel experiments and
their exact evidence boundaries. Target evidence for the initial comparison:
`hci-user-15ms-420ms`, `advertising-after-windows-params` and
`scan-after-windows-status.log`. No root cause is claimed by this comparison.

## 2026-12-01: connection failure before GATT

This is an incomplete integration record, not hardware acceptance. The owner
confirmed that the radio was close to the Cardputer Zero and that the official
phone application was disconnected before these trials.

The selected radio advertises as `UV-K10Pro-1650`, public address
`C0:00:00:00:11:53`. The Linux target runs Debian 13, kernel
`6.18.39+rpt-rpi-v8`, BlueZ `5.82-1.1+rpt2`, and a Cypress CYW4343A2 UART
controller. Its loaded patch identifies a Murata Type-1YN module.

The native Trail Mate runtime probe and an independent Linux Bleak client both
failed to establish a usable GATT session. HCI capture showed successful LE
connection completion followed by `LE Read Remote Used Features` failing with
`0x3e`, then disconnection with the same reason, before ATT traffic. The native
backend additionally reported a five-second D-Bus `Connect` timeout. Increasing
that timeout alone cannot be claimed to fix the HCI failure.

An immediate Windows diagnostic control succeeded with the same radio:

- Service `FF12`; `FFF1` read, `FFF2` write, `FFF3` notify.
- Negotiated MTU 247.
- Valid K8 handshake response identifying firmware `8.01.49`.
- Password and startup lock flags both zero.

The Windows diagnostic is not a supported Windows product backend or a
substitute for direct Linux acceptance.

### Controlled trials

| Trial | Result |
| --- | --- |
| Native runtime, radio close and phone disconnected | Connect timeout; no handshake |
| Independent Linux client with HCI capture | `0x3e` before usable GATT |
| Wi-Fi temporarily blocked during Linux client connection | Device disconnected during service discovery |
| Bluetooth adapter power cycle | Connection still timed out |
| Murata Type-1YN patch `CYW4343A2_001.003.016.0071.0017.1YN.hcd` | Connection still timed out; patch reverted |
| Windows client immediately after Linux trials | GATT and handshake successful |

The Type-1YN patch came from the [module vendor's patch repository](https://github.com/murata-wireless/cyw-bt-patch).
Its SHA-256 was
`429fb4766443c96e1ab96ac7eb65c2566349a3ee28d3af118645ed935e0b61c3`.
After the failed comparison the original patch was restored and reloaded;
its verified SHA-256 is
`5f7fb0a863f9ee8874e4ad37ccc69abbc751fdc0257cb3fdd0ba0e89378ff76a`.
Wi-Fi and Bluetooth were both confirmed unblocked, Wi-Fi power saving restored
to its original enabled state, and no diagnostic client remained connected.
The network reconnected automatically after Wi-Fi was unblocked; an explicit
connection-up fallback in the temporary script failed because of a mistyped UUID.

### Evidence and remaining gates

Raw evidence is staged under `/home/pi/trailmate-aprs-integration` on the target:
`native-rx-4.log`, `near-audit.log`, `k10-near.btsnoop`, `btmon-near.log`,
`wifi-isolation.log`, `reset-audit.log`, and `murata-audit.log`.
Windows control evidence is local under `.codex-build/k10-windows-near`.
These temporary artifacts are not committed source fixtures.

The diagnostic probe now requires an explicit callsign and returns failure if
it never reaches the forwarding-requested state or ends with a radio error.
That state means a forwarding command was submitted; it does not establish RF
reception or peer delivery. Inspect RX counters and raw notifications separately.

Before the subsequent SDR bench below, no `0x02E1` RF receive acceptance or
over-the-air TX acceptance had been achieved and no RF test transmission had
been made. The remaining direct Linux connection
investigation should distinguish controller interoperability from radio link
behavior before changing APRS framing. Product UI deployment, reconnect
acceptance, and independent SDR verification remain open.

The corrected native probe was rebuilt successfully and its failure path was
verified on the device: `forwarding_reached=0 rx=0 final_error=3`, exit status 1.
All four freshly rebuilt host test suites passed: K10 protocol, APRS service,
APRS file store, and Linux APRS runtime. These host tests do not qualify the RF
link. The temporary build swap was disabled and removed after verification;
the device's original zram swap remains active.

### Independent SDR bench preparation

The Windows diagnostic environment successfully opened a read-only IIO context
to `192.168.50.200`, identifying PlutoSDR Rev.A (Z7020-AD9361), firmware v0.38,
serial `104400b83991001212002600b4de64d170`. Both RX and TX LO powerdown flags
were 1; frequencies were 2.4 GHz and 2.45 GHz respectively. No attributes were
written and no RF transmission occurred during this preparation.

The installed SDRangel DLL reports libiio 0.17 and cannot load the selected
Python 0.25 binding. An isolated copy of the [ADI libiio 0.25 Windows release](https://github.com/analogdevicesinc/libiio/releases/tag/v0.25)
and its matching Python binding successfully read the context. The diagnostic
changes only its own process DLL search path and does not replace SDRangel or
enable a Windows Trail Mate backend.

### Confirmed stock-firmware RF receive forwarding

On 2026-12-01, the diagnostic listener completed a fresh `8.01.49` handshake
and wrote `0x0323/01` on FFF2. The currently selected channel was read back as
430.025 MHz with APRS RX enabled; no NVM values were changed during this trial.

A finite Bell 202 1200-baud AFSK/NFM waveform from PlutoSDR at 430.025 MHz,
2.4 MS/s and 2.5 kHz deviation was transmitted using small noncyclic DMA blocks.
At TX hardware gain -40 dB, the radio returned one complete 144-byte K8 FFF3
notification, type `0x02E1`, payload length 132, normalized AX.25 length 42:

```text
BI8TCX-15>APRS:>TM RX bench BI8TCX 024349
```

The K8 CRC was verified and all 42 normalized bytes matched the generated
transmit frame. The transmitted AX.25 FCS was independently recomputed during
evidence verification; it is not included in the radio's normalized payload.
Notification SHA-256:
`2221693adb2d9b32680c4c1e7311dfb66d89bf0c8373907ff480e068f6d9bed6`.
The exact capture is replayed in `tests/radio_uvk10pro/test_k10.cpp`, including
nonzero reserved bytes and uninitialized tail. The adapter test verifies one
complete owned RX frame, exact normalization, radio-reported FCS provenance,
raw diagnostic capture and absence of fabricated RSSI. The test passed.

Raw evidence remains local under `.codex-build/k10-rf-listen-5`,
`.codex-build/aprs-rf-burst-6` and `.codex-build/k10-rf-verified.json`.
The prior -60 dB burst completed but produced no observed RX notification.

Bench preparation found that IIO writes while ENSM was `sleep` returned EINVAL
on both Windows and Linux; changing to `alert` enabled the same write. A large
DMA allocation triggered an SDR kernel fault, requiring one ordinary reboot.
After reboot, smaller buffers worked. A Python immutable-buffer mistake was
fixed before the first successful burst. Following each completed trial the
original sampling rate, frequencies, bandwidth, gain and standby power state
were restored and read back; both LO powerdown flags were 1.

This proves the stock radio's RF-to-BLE forwarding path. It does not qualify
Cardputer Zero's direct Bluetooth connection, the full product UI, or host-to-
radio TX delivery. Those acceptance gates remain open.

A later direct Linux comparison forced a 30 ms connection interval (MGMT
minimum=maximum=24, supervision timeout=400). HCI confirmed exactly 30 ms, but
the connection still failed with `0x3e` before GATT. The bounded audit and
monitor exited; the original per-peer parameters 24/40/0/42 were restored with
successful MGMT completion. This rules out the tested fixed-30-ms hypothesis,
not all controller interoperability causes.

### User-confirmed cold restart and initiator address comparison

The user fully restarted both the radio and Cardputer Zero. The first test
afterward used the native Pi probe; no Windows Bluetooth client connected
first. Pi time synchronization was confirmed and the controller was powered.
The native probe returned exit 1 without reaching forwarding or receiving data.
Its five-second D-Bus timeout occurred before completed GATT discovery.

An independent Linux audit then explicitly selected LE discovery and allowed a
40-second connection window. It found the peer quickly but repeatedly observed
LE connection completion followed by remote-feature exchange failing with
`0x3e`, before GATT. Thus increasing the application timeout alone did not
establish a usable link.

A subsequent address-type comparison enabled temporary local privacy through
the [BlueZ 5.82 Management API](https://github.com/bluez/bluez/blob/5.82/doc/mgmt-api.txt).
The first powered-on attempt was rejected without changing the setting; the
powered-off configuration sequence succeeded. HCI confirmed Random own-address
mode (0x03). The same link failure persisted. After the bounded test, privacy
was restored off, the controller was powered on, no devices remained connected,
and no local identity key file had been created. Radio firmware and NVM were
not changed by these comparisons.

Evidence on the target: `cold-first-rx.log`, `cold-first.btsnoop`,
`cold-long.log`, `cold-long.btsnoop`, `rpa-audit-2.log` and `rpa.btsnoop`.
A different USB Bluetooth controller was requested as the next controlled
hardware comparison. No controller fault or full Linux acceptance is claimed
without that comparison.

### HCI user-channel comparison without a remote-features command

A later bounded diagnostic used bluetoothctl's HCI user channel, which bypasses
normal kernel HCI processing. The available command and ownership behavior were
checked against [BlueZ HCI documentation](https://github.com/bluez/bluez/blob/master/doc/hci-protocol.rst)
and the [bluetoothctl HCI submenu](https://github.com/bluez/bluez/blob/master/doc/bluetoothctl-hci.rst).
Preflight required the single internal controller, no connected devices, power
on and the original privacy-off state. No daemon configuration, radio NVM, ATT
payload or APRS command was changed/sent.

The observation trace contains exactly Reset, Write LE Host Supported, Set
Event Mask, LE Set Event Mask and LE Create Connection commands. Their setup
completions succeeded. It contains no host LE Read Remote Used Features command
(`0x2016`). The target address, public address type, interval bounds and timeout
match the earlier managed comparison. The controller reported connection
completion at 4.678013 seconds and disconnect at 5.041710 seconds, reason
`0x3e`: a 0.363697-second reported-link lifetime. Skipping that host command
therefore did not establish a usable link in this tested configuration.

This excludes the narrow hypothesis that removing the host's remote-features
request alone fixes the observed failure. It does not identify a defective
controller or rule out controller-autonomous procedures, radio firmware or
interoperability causes. No GATT/APRS acceptance follows from connection-complete
status alone.

The diagnostic ended in approximately 13.5 seconds, closed its HCI client and
monitor, restored controller power and matched the original reported settings.
bluetoothd remained active and no devices remained connected. Root-protected
evidence is under `hci-user-no-features` in the integration work directory:
`observation.txt`, `trace.btsnoop`, `before.txt`, `after.txt` and the analyzed
`verified-receipt.json`. This is new negative hardware evidence, not a change to
the production plugin or an HCI-user-channel product workaround.

## Bluetooth request to independent RF receive: passed

The operator explicitly authorized choosing an amateur-band frequency and
confirmed a 5 W radio setting. The diagnostic read and backed up the current
8.01.49 profile: main A, channel record 0, RX/TX 430.025 MHz, APRS TX channel 0,
APRS RX enabled, power field 2. The existing frequency already matched the test,
so no NVM write command or frequency/power change was needed. The maintenance
read exited with its known soft-reboot command before the packet trial.

A Windows diagnostic BLE central sent exactly one `0x02DD` request with the
same layout as the production adapter: fixed 132-byte payload, length including
AX.25 FCS, reserved bytes zero, body/FCS and zero tail. The radio returned
`0x02DE` payload `00020000`; status byte 0 indicates acceptance. Independent
PlutoSDR receive IQ at 430.025 MHz was NFM-demodulated, Bell-202 decoded, NRZI
decoded and HDLC-destuffed. A valid 49-byte AX.25 frame including FCS was
recovered, byte-for-byte identical to the requested frame:

- Source: `BI8TCX` (SSID 0); destination: `APRS`; no digipeater path.
- Information: `>TM TX bench BI8TCX 101705 35F7`.
- FCS bytes: `b2a8`; verification passed.
- Capture: 144179200 bytes of int16 I/Q at 2400000 samples/s.

The [thin evidence record](uvk10pro-tx-rf-evidence.json) contains the full frame
and IQ SHA256. Raw local evidence is under `.codex-build/k10-tx-rf-3`; the IQ is
not committed. An added adapter regression generates the exact captured K8
request from the same AX.25 body and consumes the measured response. It passes
while keeping runtime evidence at AcceptedByRadio, never blindly promoting
future packets to ConfirmedOnAir.

The offline decoder first recovered a generated test waveform and checked the
standard CRC-16/X25 `123456789` vector. Trial 1 failed IIO context creation and
trial 2 rejected a stale RX window; both recorded zero radio transmit attempts.
Explicit SDR preparation and BLE-first/RX-ready coordination produced the
accepted third trial. These failed preparations are not RF success evidence.

All trial processes ended. SDR readback matched the saved LO/rate/bandwidth/
gain settings; final state was sleep, RX/TX LO powerdown 1, both buffers 0,
digital loopback 0. The 5 W value is the operator's setting, not a wattmeter
measurement. This proves the measured radio/packet-port RF direction using a
Windows instrument, not native Pi Bluetooth interoperability. Together with
the earlier independent RF-to-FFF3 trial, both stock-radio RF directions have
been observed. The Pi's real HCI `0x3e` failure remains a separate open gate.
