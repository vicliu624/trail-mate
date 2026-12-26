# APRS display policy wiring and validation

The display settings were persisted but not fully applied: contact cards always
showed distance and reception age, and Node info did not present the stored
receive path. The Linux APRS presentation now applies the existing settings:

| Setting | Product behavior |
| --- | --- |
| Show age | Controls contact-card reception age and Node info's received-time text; APRS source identity remains visible when off |
| Show distance | Controls the contact-card distance text; the APRS symbol, position and card layout remain intact |
| Show path | Controls the received AX.25 route in Node info when position metadata is available; an empty known path is shown as direct |

Node info's callsign and metadata rows use the existing accent for keyboard
focus. Direction keys scroll each field and the Message action into view. The
callsign remains reachable after scrolling to Message. The map still has
symbols without persistent callsign labels.

## Native evidence

Four private-store ARM64 cases pass: Node info on/off and contact display
on/off. Settings revision advances before assertions. Contact fixtures have an
explicitly synthetic recent wall-clock timestamp; Node info uses synthetic
position/path metadata. Radio connection and RF transmission remain disabled.
The capture tool is not part of the installed application.

The tests assert age/path visibility in Node info, age/distance visibility in
the contact card, retained APRS source labels, keyboard focus reaching a fully
visible Message button, and return to the callsign. The inspected 320x170
renders preserve the existing cards and Back/Menu footer. See the
[receipt](aprs-display-policy-evidence.json).

Synthetic Node info with the settings on:

![Synthetic Node info with age and path](../images/cardputerzero/aprs-production/aprs-node-display-on-v2.png)

Synthetic contact with age and distance on:

![Synthetic contact with age and distance](../images/cardputerzero/aprs-production/aprs-contact-display-on-v2.png)

The same synthetic card policy with age and distance off:

![Synthetic contact with age and distance hidden](../images/cardputerzero/aprs-production/aprs-contact-display-off-v2.png)

Windows received-summary regression, complete ARM64 Wayland/fbdev/capture
builds, ESP stack hygiene and `git diff --check` pass. The ESP32 Pager build
also passes with the Linux APRS branches excluded. This does not qualify real
RF metadata, physical keyboard scanning or stable Bluetooth interoperability.

The product change is installed in dev11 and passes the normal launcher/hash,
UI-ready and retained-resource checks. See [deployment evidence](linux-aprs-dev11-deployment-evidence.json).
Continuous Node info age refresh without a page redraw remains a separate
engineering check; the present cases verify display policy at render time.
