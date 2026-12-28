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
opens each row directly in Chat. It checks the shared message bubbles, independent
read state, Chat badge, draft cancellation and rejection with RF disabled.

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

Use `--message-fixture` in a fresh store and run `chat aprs-message-pages` to
traverse 70 messages in both directions through Chat's regular history controls.
In a separate `--fixture-only` store, `chat aprs-message-rejected` verifies that
disabled RF keeps the unsent draft in the standard composer.

## Incoming notification regression

Run the production capture executable and the fixture generator on the same
Linux target. The integration runner creates a private BlueZ bus, checks its
owner and rejects any radio transmit command. Each output directory must be
new or empty. Use a private HOME and keep LoRa disabled.

```sh
work=$(mktemp -d)
export HOME="$work" TRAIL_MATE_LORA_DISABLE=1 TRAIL_MATE_DESKTOP_NOTIFICATIONS=0
for kind in message report; do
  python3 tests/bluez_aprs_integration/run_ui_test.py \
    --capture "$(command -v trailmate_linux_cardputer_zero_screenshot_capture)" \
    --seed "$(command -v aprs_ui_render_fixture)" \
    --output "$work/$kind" --"$kind"-notice --release-ui
done
```

The message case requires one committed message, one unread item, a visible
Chat badge and the shared notification preview on the dashboard. The report
case checks the same widget on Map. Neither case uses a physical controller.

## Live Chat refresh

Use the same private runner with `--live-chat thread` and `--live-chat list`
in separate empty output directories. The capture first displays the initial
message. The fake radio then delivers three separately numbered messages,
including two with identical text, while the selected screen stays open.
The test uses the production shell loop without driving the Chat controller
directly. Both cases require a system notification and four durable records.
The latest conversation must render both identical bodies and mark the new
messages read. The Messages list must update its preview and show three unread.
The previous dashboard test alone cannot detect a missing Chat update tick.
