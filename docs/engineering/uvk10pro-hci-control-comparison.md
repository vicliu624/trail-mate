# UV-K10 Pro host-controller comparison

Status: the Linux internal-controller fault is unresolved. This comparison
narrows the next experiment; it does not promote a diagnostic configuration.

## Successful Android control versus Pi trial 18

The Android control uses the unmodified official 1.2.0 APK on Android 14.
The Pi trial uses the production adapter in the existing temporary diagnostic
profile, including the 250 ms kernel delay, private BlueZ daemon, MTU 247,
coexistence mode 1, 7.5 ms initial interval and two-channel map.

| Observation | Official Android APP | Pi diagnostic trial 18 |
| --- | --- | --- |
| Remote-feature command after HCI connection complete | 1.383 ms | 285.398 ms |
| Remote-feature response | Success, `2100000000000000` | Success, same features |
| Discovery / MTU order | Real service, characteristic and descriptor discovery precedes MTU exchange | MTU exchange precedes discovery |
| Effective ATT MTU | 247 | 247 |
| Effective maximum TX / RX data length | 251 / 251 octets | 251 / 251 octets |
| Firmware response | Complete 64-byte notification, `8.01.49` | Complete 64-byte notification, `8.01.49` |
| RF return | One exact 42-byte AX.25 match in a CRC-valid 144-byte `0x02E1` notification | No RF-return notification before timeout |
| End of observation | Local termination after 199.373462 seconds | Connection Timeout (`0x08`) |

Android's initial connection interval is 45 ms, temporarily changes to 7.5 ms
during discovery, and settles at 15 ms. Its supervision timeout is 5 seconds.
The Android HCI trace records actual discovery traffic before the APP's later
`discoverServices()` completion; the latter callback alone must not be treated
as proof that no discovery occurred or that all results came from a cache.

The Android sequence reads remote features immediately and still receives the
RF packet with DLE enabled. Immediate feature reading and 251-byte data lengths
are therefore not universally incompatible with this radio. This does not
exclude a controller-specific ordering defect on the Pi. Discovery ordering is
an observed difference, not an established cause: the stock Pi also fails
before any ATT exchange, where changing GATT discovery cannot repair the
initial failure.

Pi trial 19 changes the effective TX maximum to 27 octets but leaves the RX
maximum at 251. Its handshake write times out before forwarding. It is not a
successful test of receiving small radio fragments.

## RF evidence and remaining boundary

The retained native air captures contain timely CRC-valid peer ACKs followed
by repeats of the Pi's previous sequence number. Two independent estimators
measure approximately 247–253 kHz relative carrier separation. Separate DTM
controls on the stock Pi controller accept 97–98 of 100 nominal-offset packets
but only 5–8 of 100 at a generated -225 kHz offset with otherwise matched
37-byte/27-byte tests. Shortening to 8 bytes improves the negative-offset
result to 38/100, which remains unreliable. See the existing
[air comparison](uvk10pro-native-ble-air-comparison.json) and
[DTM receipts](uvk10pro-ble-dtm-evidence.json).

These results identify an RF acquisition contribution. They do not establish
absolute oscillator compliance, prove a sole cause, or identify an available
production calibration command.

The PHYPLUS reference SDK exposes internal frequency-offset and crystal-cap
settings. Its two-characteristic OTA application service documents an INFO
query separately from commands that enter OTA or reset. One bounded Windows
INFO query to the matching two-characteristic service received no response
within five seconds. No alternate opcode was tried. This is an inconclusive
module-identification result, not proof of the chip model, boot version or
calibration support. A subsequent stock Pi scan observes
`C0:00:00:00:11:53`, public address, `UV-K10Pro-1650` again. The handset is not
used for this query and remains assigned to the higher-priority task.

## Next controlled comparison

A USB Bluetooth controller on the same Pi would preserve the Linux kernel,
BlueZ daemon, probe executable, radio, RF stimulus and application protocol
while changing the controller. It is a diagnostic control, not a replacement
for the internal-controller product requirement. Availability has been asked
of the operator; no device has been assumed available and no purchase requested.

No product change is needed to select the test controller. The existing
`BluezRadioCentral` requires exactly one powered controller when no explicit
adapter path is supplied. Record both controllers' addresses, chip/firmware
versions and original power states, power only the selected idle controller,
and use the corrected probe with fresh private state. Preserve other clients
and restore the original power states afterward. Capture HCI for the selected
controller, qualify forwarding before RF stimulus, and require an exact RF
packet match plus a live final link. Probe exit zero alone does not require
an RF packet and is insufficient for this comparison.

If the alternate controller succeeds, the remaining fault is specific to the
internal-controller path under the tested Linux software. If it fails, retain
the first differing HCI/air event and revisit the shared host path; do not
automatically attribute the result to the radio or declare the controller
replacement a fix.

Sources: [official Android evidence](uvk10pro-official-android-evidence.json),
private trial 18/19 HCI traces, and the vendor's
[SDK distribution page](https://en.phyplusinc.com/support/5.html).
The official SDK archive returned HTTP 403 during this review; the unmodified
vendor reference files were read from the public
[SDK source mirror](https://github.com/SoCXin/PHY6222/tree/master/src/PHY62XX_SDK_3.1.1).
Those files are references, not the K10 module's recovered firmware.
