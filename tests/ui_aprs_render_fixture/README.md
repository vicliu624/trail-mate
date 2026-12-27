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

## SSID and keyboard regressions

On Linux, use a new private directory for each run. The fixture writes unread
messages for the same peer under local SSIDs 0 and 7, with 7 active. The capture
opens each row through Messages and its contact actions. It checks the displayed
text, independent read state, draft cancellation and rejection with RF disabled.

```sh
work=$(mktemp -d)
export TRAIL_MATE_SETTINGS_ROOT="$work/state" TRAIL_MATE_SD_ROOT="$work/sd"
export TRAIL_MATE_CACHE_ROOT="$work/cache" TRAIL_MATE_LORA_DISABLE=1
aprs_ui_render_fixture --ssid-fixture "$work/state/aprs"
trailmate_linux_cardputer_zero_screenshot_capture "$work" chat aprs-ssid-history
```

Run the same capture tool with `chat aprs-return-focus` and
`settings aprs-return-focus` to check the keypad binding, the default LVGL
group and the original focused widget across repeated open/close cycles.
