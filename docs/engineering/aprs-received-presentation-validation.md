# APRS received-data presentation and notification validation

The display and notification settings have separate responsibilities:

| Setting | Effect | Retained data |
| --- | --- | --- |
| Station categories | Selects categories shown by the APRS map layer | Observations remain available |
| Destination filter | Full case-insensitive AX.25 destination match, including SSID, on the map | Observations remain available |
| Report popups / Report sounds | Independently selects notification categories | Display filtering does not change this policy |
| Contact Ignore | Suppresses that exact callsign/SSID on the map and in new notifications | Contact and received-message history remain available |

## Verified on 2026-12-02

The Windows native LVGL map test uses the production `MapLayer` on a 320x170
display. It verifies seven category bits, an empty mask, case-insensitive full
destination matching, SSID distinction in ignored contacts, intersecting
filters, disabled-layer/APRS visibility and invalid/non-finite positions.
Filtering does not remove the source observations. Existing identity, focus,
click and marker retirement cases still pass.

The queue test checks all seven report categories against four popup/sound
combinations, independent display filters, exact ignored identity, disabled
APRS, invalid categories and the 32-slot queue's overflow/FIFO behavior.

The received-data test starts with encoded AX.25 input at the canonical packet
port and uses the actual decoder, core service and file store before observing
notifications. Windows and Cardputer Zero ARM64 runs both pass. Cases include
position reports, ignored/unignored SSIDs, incoming private messages, duplicate
messages, sound-only status reports and malformed positions. Typed APRS
identities and destinations are preserved. Ignored messages are retained
without notification. All eight frames are released and transmit submissions
remain zero. The [receipt](aprs-received-presentation-evidence.json) records
target executable and log hashes.

## Limits

This qualifies synthetic packet-port ingress and software presentation policy.
The seven-category map/queue fixtures do not prove every category's wire
encoding through the decoder. Native radio ingress, physical keyboard, sound
output, screen wake and stable Bluetooth operation remain separate acceptance
gates. Installed dev10 application code is unchanged by this test-only work.
