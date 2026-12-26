# APRS native UI render fixture

This standalone Linux test helper writes a new, empty private capture store.
It is not linked into or packaged with Trail Mate. Invoke it with
`--fixture-only <private-settings-root>/aprs` before starting the native capture
tool with that same private settings root.

The contact and message are explicitly labeled UI fixtures. The person symbol
is synthetic layout data, not a symbol recovered from the measured RF status
packet. No position is created, the radio adapter remains disabled, and RF TX is
disabled. Never point this helper at an installed application's settings store.
The helper refuses existing settings, contact or message files.

`--display-fixture` has the same disabled radio/TX behavior and adds an
explicitly synthetic recent wall-clock observation time. Use it only in a new
private store to verify the contact card's Show age setting. It is not evidence
of RF reception or qualified GNSS/time metadata from a radio.
