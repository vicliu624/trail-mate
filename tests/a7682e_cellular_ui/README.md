# Cellular UI and launcher input tests

This test links the 240 × 320 cellular pages against LVGL 9.4 and sends
input through its keypad and pointer drivers. An in-memory display and test
cellular port exercise the Phone, Messages, Mail and Wireless entry points.
The dial pad test taps all twelve keys by screen coordinate, holds zero
for a plus sign, and checks single-character and full-number deletion.
It checks that W enters 1 in number fields and remains a letter in message text.
The Phone and Home menus use the shared bottom bar. Their input checks cover
opening, selecting actions, dismissing from outside and restoring focus.
The test also verifies callback confirmation, editing during call interruptions,
draft recovery, SMS submission feedback, inbox paging, replies, account
navigation, mobile data preferences, network time requests and both
directions of the airplane-mode confirmation prompt.
It uses the firmware's 16-pixel Unifont cells without external language packs.

The test port simulates microphone muting, voicemail pickup, message playback
and blocked callers. It checks the default answer delay and one adjustment,
callback confirmation, and cancellation before blocking or deleting. No audio
is captured or played and no message files are created.

The companion launcher test runs the production T-Deck Pro shell with a
14-entry catalog. It checks focus across a partially filled second page,
keyboard help, Enter, Phone and Messages shortcuts, Wireless navigation,
category filtering and the status header. Both tests share the same display
and PNG capture.

The default build uses the T-Deck Pro PlatformIO copy of LVGL. To use an
existing LVGL 9.4 checkout elsewhere, add `-DLVGL_DIR=/path/to/lvgl` to the
configuration command.

```sh
cmake -S tests/a7682e_cellular_ui -B .codex-build/a7682e-cellular-ui
cmake --build .codex-build/a7682e-cellular-ui --config Debug
ctest --test-dir .codex-build/a7682e-cellular-ui -C Debug --output-on-failure
```

Pass an output directory to the test executable to capture PNG previews.
The images use synthetic data, the LVGL frame buffer and the T-Deck Pro
RGB565-to-monochrome threshold. The test creates the directory if needed.

```sh
# Single-configuration generator
.codex-build/a7682e-cellular-ui/cellular_ui .codex-build/cellular-previews
.codex-build/a7682e-cellular-ui/launcher_ui .codex-build/cellular-previews

# Visual Studio generator
.codex-build/a7682e-cellular-ui/Debug/cellular_ui.exe .codex-build/cellular-previews
.codex-build/a7682e-cellular-ui/Debug/launcher_ui.exe .codex-build/cellular-previews
```

The [UART and PDU tests](../a7682e_cellular/) cover the modem side of the
cellular port separately. Physical keypad mapping and e-paper refresh still
require device checks.
