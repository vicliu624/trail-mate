# APRS system sleep integration tests

Build this target on Linux with GIO, or cross-compile it using the project's
GNU AArch64 sysroot. Run with the distribution Python that provides PyGObject:

```sh
python3 tests/aprs_system_sleep/run_test.py \
  --binary /absolute/path/to/aprs_system_sleep_test \
  --output /absolute/path/to/new-results
```

The runner owns a private D-Bus daemon and a fake logind Manager. It transfers
real Unix pipe descriptors through `Inhibit`, and checks their release by EOF.
No system power method, real Bluetooth socket, or installed settings are used.
The C++ executable refuses an ordinary system bus address.

The monitor case checks preparation holds the descriptor until quiescence,
daemon loss does not resume work, a returning daemon restores the inhibitor,
resume obtains a new inhibitor, untrusted senders are ignored, and teardown
closes every descriptor. The runtime case checks native logind events gate
radio admission, wake preserves an independent public pause lease, and
persisted APRS/RF permissions stay disabled.

These are real GIO/FD integration tests, not physical system suspend or active
radio shutdown timing qualification. Existing BlueZ suspension/pending-TX
tests cover the adapter's asynchronous stop and uncertain-send behavior.
