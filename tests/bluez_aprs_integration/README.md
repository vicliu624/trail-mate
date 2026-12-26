# Private BlueZ/APRS integration test

This Linux-only test runs the production `trailmate_radio_aprs_probe` against a
GIO D-Bus peer on a dedicated private bus. It never opens an HCI socket, pairs a
device or enables RF transmission. The runner verifies the peer's bus-owner PID
before launching the probe with its child-only system-bus address override.
The actual system bus and Bluetooth daemon are not reconfigured.

`--pending-tx` holds a simulated TX write, suspends the runtime, and resumes a
new connection. The peer then returns the old write reply and emits an old
0x02DE before a diagnostic marker. The probe waits for that marker and a worker
barrier before checking that OutcomeUnknown remains. These local receipts are
distinct from a matching remote APRS ACK; the core regression covers that
confirmation after restart. No real RF transmission occurs.

The peer requires `SetDiscoveryFilter` with `Transport=le` before discovery.
The runner verifies that initialization establishes the filter and service-owner
recovery establishes it again before any subsequent discovery.

Requirements: Python 3 with PyGObject/GIO, `dbus-daemon`, an executable Linux probe
built with GIO, and a synchronized kernel clock for the production handshake
time policy. Example:

```sh
python3 tests/bluez_aprs_integration/run_test.py \
  --probe /path/to/trailmate_radio_aprs_probe --output /path/to/new-empty-output
```

The peer returns the handshake notification before acknowledging the GATT write,
then requires the forwarding request to wait for completion. It replays the
measured stock-firmware notification in three chunks and emits a clearly
synthetic direct message. Acceptance requires both normalized frames, the typed
conversation, exact raw chunk recording, RX-only commands and completed
disconnect. The output contains logs and a machine-readable receipt.

`--fail-first-connect` injects one failed Connect followed by a Disconnect
NotConnected error. The probe must release its old local device binding and
perform exactly one successful retry rather than staying Busy. It can be
combined with `--restart-after-rx` to exercise both recovery paths. The runner
checks cleanup, connection count, normalized frames, raw data, a single message
notice and stable manual disconnect.

`--disconnect-not-connected` makes the final Disconnect return NotConnected
after the peer is already offline. The probe must finish Disabled/error 0 and
remain disconnected. This may be combined with both recovery flags. The current
adapter already ignores transient failures while stopping; this case adds
regression coverage rather than requiring another production change.

This verifies the real GIO/adapter/runtime/core/store path at the D-Bus boundary.
It does not qualify controller interoperability, RF modulation or physical
radio-to-Pi Bluetooth reception.

## Native map UI path

`run_ui_test.py --capture /path/to/capture --seed /path/to/aprs_ui_render_fixture
--output /empty/output` creates an owned private bus and verifies its BlueZ
owner PID before seeding an empty private store. The nonshipping seeder's
`--private-radio` mode selects the fixture peer and enables RX-only startup
reconnect with all message popup/sound settings off. The peer adds one clearly
synthetic remote position near the map's default center. No local GNSS fix is
injected. The production capture tool waits for a normalized station position
and renders the actual Map page. Use `--open-marker` to dispatch the rendered
marker's click event and capture APRS Node info. This is callback-path evidence,
not physical pointer/keyboard hit-testing.

The runner checks native capture success and RX-only command order. Its receipt
deliberately requires separate visual inspection. Tile availability depends on
the private SD contents; a missing map tile is not a successful basemap test.

`--keyboard-marker` uses the capture tool's ordinary Tab and Enter input events
to reach the map marker. It requires focus to survive 600 ms of periodic
refresh, then requires the visible APRS Node info title and fixture callsign.
It does not dispatch a synthetic marker click or directly assign focus. The
runner now also sets `TRAIL_MATE_LORA_DISABLE=1` in its child environment. This
qualifies the application keyboard-event path, not physical keyboard hardware.

Use `--report-notice` for the native report popup path. The private seeder enables
only position-report popups, keeps RF TX and message notices off, and the peer
delays its position until after navigation. The capture action requires the
notice to be visible. Inspect the resulting PNG for the actual category and
Dismiss presentation; other report classes are covered by policy/core tests,
not by this screenshot.

Pass `--restart-after-rx` to release the private service name after the first
receive cycle and restore it one second later. The probe enables automatic
reconnect. Acceptance then requires two complete handshake/forwarding cycles,
four received frames, exact raw chunks, no lingering backend error, and a
three-second quiet interval after manual disconnect. The fixture retains its
process and D-Bus connection while releasing ownership: this exercises the
name-owner boundary, not a physical controller reset or real daemon process
restart. `--connect-delay-ms 6500` separately checks the longer Connect budget.
