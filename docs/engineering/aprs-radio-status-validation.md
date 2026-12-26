# APRS radio status presentation

The connection page previously read radio status only during redraw. A native
test paused the real runtime while leaving the page open: the backend entered
Suspended, but the UI did not update. The same private-store case now passes
with Paused/Disabled transitions and the focused control preserved.

The page timer updates existing connection/diagnostic labels from the published
radio snapshot. Scanning and Suspended have explicit display names. Diagnostic
firmware and RX/loss counters also update without rebuilding the page.

A second ARM64 test uses an owned private D-Bus and the existing fake BlueZ
peer. Its connection is delayed ten seconds. The real runtime then performs
the handshake and receives synthetic frames; the open diagnostic page updates
to firmware 8.01.49 and its RX count while retaining the body and footer focus.
The private peer's unique bus owner is checked against its process ID. No real
HCI socket or RF transmission is used. See [receipts](aprs-radio-status-evidence.json).

![Private-bus synthetic diagnostic update](../images/cardputerzero/aprs-production/aprs-radio-diagnostics-private.png)

This qualifies UI snapshot propagation, not stable physical Bluetooth. Scan
empty/error completion presentation, peer selection, physical keyboard and
production-radio RX/TX remain separate acceptance items.

This change is installed in dev14. The normal launcher/hash, UI-ready,
clean-exit and retained-resource checks pass; the 18 existing native UI cases
also pass after this change. See [deployment evidence](linux-aprs-dev14-deployment-evidence.json).
