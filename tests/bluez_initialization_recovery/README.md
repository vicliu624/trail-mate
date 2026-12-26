# BlueZ initialization recovery

Build this Linux-only test with CMake and GIO development files. Run it through
`run_test.py`, passing `--probe`, `--peer-script` pointing to
`tests/bluez_aprs_integration/fake_bluez.py`, and an empty `--output` directory.
The runner also requires Python PyGObject and dbus-daemon.

The private peer initially exposes one controller with Powered=false, then
changes it to true after three seconds. The production BluezRadioCentral
instance must fail its first initialization and subsequently succeed without
being reconstructed. The runner verifies the private BlueZ owner's PID and
passes the private bus override only to its child. It leaves the real system
bus and real Bluetooth controller untouched.

This tests recovery from an initial unavailable controller, not recovery from
an established connection's BlueZ daemon restart or a physical controller loss.

Pass `--fail-first-filter` to start with a powered controller but reject the
first `SetDiscoveryFilter` call. The same production backend instance must
reject initialization and subsequently recover with an explicit LE filter.
The runner preserves the probe exit code for both passing and failing runs.
