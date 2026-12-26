# APRS Node info live reception age

Node info previously formatted reception age only when the page was drawn.
The current source retains the selected packet's provenance and updates the
existing age label from the page timer. It changes text only when the formatted
value changes; it does not rebuild the body or switch to a newer observation.
The non-owning label pointer is cleared before redraw destroys its objects.

## Native verification on 2026-12-02

Eight private-store ARM64 UI cases pass: Node info and contact cards with all
display options on/off, plus age-only, path-only and distance-only combinations.
In the four Node info cases the test focuses Message, saves the body's scroll
position and child count, watches for body deletion and waits 1.4 seconds.
Reception age advances when enabled. With age off the source-only text remains
unchanged. The body is not deleted, label identity/child count/scroll are
unchanged, and Message retains focus. Keyboard navigation can return to the
callsign. The contact cases verify age and distance independently.

The [receipt](aprs-live-age-evidence.json) contains capture/fixture hashes and
per-case log/image hashes. These are synthetic private fixtures with radio and
RF TX disabled. Both ARM64 application frontends and the capture tool build;
the received-summary test, ESP stack guard and diff checks pass.

The fix is installed in dev12. The normal launcher, executable hashes,
UI-ready marker and clean exit are verified in
[deployment evidence](linux-aprs-dev12-deployment-evidence.json).
Physical key scanning and real radio interoperability are not qualified here.
