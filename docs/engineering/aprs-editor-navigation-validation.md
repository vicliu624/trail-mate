# APRS editor keyboard validation

Native ARM64 replay reproduced a value-changing navigation bug: Down moved
focus from Mic-E to Position but also unchecked Mic-E. LVGL's checkable-widget
default processed the key before the page callback. The unchanged navigation
case failed before the fix and passed after registering the page callback with
`LV_EVENT_PREPROCESS`. Navigation keys are consumed before widget defaults;
Enter and text editing retain their widget behavior.

The impact analysis reports LOW risk with three direct callers of `focusable`
in the APRS page module. The change is Linux-only and does not change radio
transport, persisted settings layout, or ESP32 Bluetooth roles.

Eighteen private-store device UI cases pass: category save/cancel, dropdown
save/cancel, number save/cancel/rejection, eight display/live-age combinations,
symbol-menu keyboard use and overlay save/cancel. Saved values appear on the
original field with restored focus; cancellation preserves the settings
revision. Category rows now show All, None or a selected count instead of a raw
bit mask. See [receipts](aprs-editor-navigation-evidence.json).

The images below are native 320x170 renders with synthetic private data:

![Rejected number remains editable](../images/cardputerzero/aprs-production/aprs-editor-invalid-number.png)

![Readable category selection count](../images/cardputerzero/aprs-production/aprs-editor-category-summary.png)

![Saved dropdown value](../images/cardputerzero/aprs-production/aprs-editor-choice-saved.png)

The capture executable is not shipped. These cases do not qualify physical
keyboard scanning, live RF data, or stable radio interoperability.

The fix is installed in dev13. Normal launcher/hash, UI-ready and clean-exit
checks pass, along with the retained-resource audit. See
[deployment evidence](linux-aprs-dev13-deployment-evidence.json).
