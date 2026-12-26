# UV-K10 Pro Bluetooth stability checkpoint

The approved UI and interaction design are retained. Bluetooth interoperability
is unresolved; the installed `1.3.0-rc.1` candidate is not hardware acceptance.

The [official Android positive control](uvk10pro-official-android-evidence.json)
now records a real 1.2.0 APP connection on Android 14 for 199.37 seconds, ended
locally to return the shared handset to its higher-priority task. One complete
144-byte 0x02E1 notification has a valid K8 CRC and exactly matches the independently
generated 42-byte AX.25 RF packet. A second notification is visible in logcat but
has no retained raw payload. The APP control succeeds with immediate remote-feature
reading and negotiated 251-byte data lengths in both directions; neither immediate
feature reading nor DLE alone is universally incompatible with this radio. This
single connection is not long-duration or reconnect acceptance. No further handset
commands are permitted without a new coordinated handoff.

## Reproduce the stock failure

With the normal Bluetooth service active and no other client connected, capture
HCI in one terminal and run the existing RX-only probe as pi in another:

```sh
sudo btmon -i hci0 -w /tmp/k10-stock.btsnoop
```

```sh
/home/pi/trailmate-aprs-integration/rc1-probe-verdict/probe \
  --peer C0:00:00:00:11:53 --callsign BI8TCX \
  --seconds 30 --state /tmp/trailmate-k10-stock-check
```

Use a fresh state directory. No `--text` is supplied, so RF TX permission stays
disabled. The probe is built from `tools/radio_aprs_probe`; its corrected binary
hash is recorded in `aprs-probe-link-verdict-evidence.json`. Stop the monitor
after the probe exits. The observed stock result is pre-ATT `0x3e`; compare
`rc1-link-control-summary.json` in the device integration directory for the
interval and scan-quiescence controls.

## Observed facts

- The stock controller/daemon sees the radio after the operator's reboot.
  Initial link establishment then fails with HCI `0x3e` before ATT traffic.
- Separate 7.5 ms initial-interval and scan-quiescence controls still fail.
  Neither control establishes a sufficient repair.
- The previously recorded complete diagnostic profile reaches firmware
  `8.01.49`, handshake and forwarding. That profile includes temporary kernel,
  daemon, MTU, coexistence and connection settings; it is not a minimal fix.
- A later trial reaches forwarding and subsequently reports Connection Timeout
  (`0x08`). Completing handshake once is not continuous-link success.
- Windows receives the fresh 42-byte `BI8TCX-13` RF status packet ending
  `150308` as an exact `0x02E1` match. The notification lengths are 64 bytes for
  the firmware response and 144 bytes for the RF return. This proves that tested
  radio/protocol direction, not Pi reception.
- A diagnostic suggested-data-length setting of 27 was accepted and read back,
  but its trial failed during a GATT write before a qualified receive gate.
  It does not prove whether small link-layer fragments fix RF-return stability.

## Corrected verdict

The old probe could exit zero after forwarding had been reached even when the
last snapshot was Idle with no error. The corrected probe requires a live final
link and rejects unexpected loss in non-recovery runs. A private-bus regression
injects a disconnect after receiving: the old executable incorrectly exits zero;
the corrected executable exits one. Receive, intentional recovery, suspension and
pending-TX cases retain their expected results. See
`aprs-probe-link-verdict-evidence.json`.

No definitive root cause or deployable stability repair is claimed. Carrier and
timing observations remain hypotheses until controlled evidence identifies the
required change. Further work must use a receiver-ready RF gate, explicit link
continuity and exact packet matching; another successful handshake is insufficient.

## Trace review after the stability checkpoint

Trial 18 has an ATT Write Response for forwarding at HCI-relative
17.346375 seconds and a Connection Timeout at 56.440318 seconds. Decoding the
retained btsnoop with `btmon -T` places these at 2026-12-02 23:05:12.346375 and
23:05:51.440318 device-local time. The finite RF stimulus carries the UTC
identifier `150539` and its buffer submission completed. No RF-return ATT
notification appears between forwarding and disconnect. The remaining idle
link-layer traffic is not visible in HCI; these timestamps cannot establish
that an APRS notification caused the timeout. An air capture is required for
that attribution.

Trial 18 negotiates TX/RX maxima of 251 octets and 2120 microseconds. Trial 19
does change the effective TX maximum to 27 octets and 328 microseconds, but its
RX maximum remains 251 octets and 2120 microseconds. A successful Suggested
Default Data Length write therefore does not constrain the radio's outgoing
notifications to 27-byte fragments. Trial 19 receives no handshake notification
and ends with a local disconnect after the GATT write timeout. It is not a
qualified small-notification or APRS receive test.

Existing WLAN-off production-probe controls already reach enumeration,
subscription and handshake submission before a connection timeout. Simply
turning WLAN off is not a sufficient repair and need not be repeated as an
untested hypothesis. The prior receiver-offset and air-ACK controls identify
an RF acquisition contribution; they do not identify a single sufficient
production fix. No additional parameter permutation or product change was
made during this trace review.

## Restored state

The last diagnostic and independent watchdog have ended. The stock kernel module
is loaded, the normal Bluetooth service is active, initial interval defaults are
24/40 units, and suggested data length is restored to 251/2120. The temporary
daemon configuration was removed. System module files and radio NVM were not
modified. PlutoSDR is in sleep with both LO powerdown values equal to one.
The installed candidate and normal user data are retained.
