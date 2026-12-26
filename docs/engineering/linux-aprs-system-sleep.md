# Linux APRS system sleep lifecycle

The Linux APRS worker now watches logind `PrepareForSleep` events and owns a
`sleep` delay inhibitor. It does not request system suspend or block idle/sleep
indefinitely. Display blanking does not activate this lifecycle. The event and
descriptor sequence follows the [systemd inhibitor protocol](https://systemd.io/INHIBITOR_LOCKS/).

The native logind hold is separate from public maintenance, realtime and
SystemSleep leases. Preparation gates new radio admission and invokes the
existing transport stop, durable message-state and capture work. The delay
descriptor is released after quiescence or before the bounded logind deadline.
The suspension hold remains until resume; resume reacquires a delay descriptor
and releases only the native hold. Selected-peer recovery and uncertain-send
handling remain owned by the existing runtime and service policies.

If logind disappears while preparing, that is not treated as a resume. The
replacement owner's PreparingForSleep property is queried before releasing
the hold. Signals are accepted through the named-service GDBus proxy, so a
different bus sender cannot inject preparation events. Missing logind/GIO or a
denied inhibitor does not prevent normal application use; a denied descriptor
is logged and preparation remains best effort without guaranteed delay.

## Evidence and limits

On 2026-12-02, native ARM64 monitor and runtime tests passed on an owned private
D-Bus. They exchange real Unix pipe descriptors and verify close by EOF,
daemon owner loss/recovery, non-owner signal rejection, independent hold
ownership and unchanged disabled APRS/RF permissions. See the
[receipt](aprs-system-sleep-evidence.json) and
[test instructions](../../tests/aprs_system_sleep/README.md).

The rebuilt probe also passed the existing private BlueZ baseline, pending-TX,
daemon/connection recovery and suspension cases. The Windows runtime fallback
test passed. The Linux Wayland and fbdev application builds passed.

Installed dev10 also passes the normal pi-user launcher check: real logind lists
the application's `sleep`/`delay` inhibitor during execution and releases it
after exit. See [deployment evidence](linux-aprs-dev10-deployment-evidence.json).

Cardputer Zero reports `CanSuspend = na`; no actual system suspend was attempted.
Private-bus tests do not establish physical radio stop timing, real system
sleep/wake, or stable UV-K10 Pro controller interoperability. Native delayed
writes and local receipts remain separate from remote APRS acknowledgements.
