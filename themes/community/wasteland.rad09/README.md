# Wasteland RAD-09

An amber instrument display with a vertical command list. Jump to the largest unread backlog, select settings categories by number and keep a reference archive while comparing extension sizes.

![T-Deck primary launcher in the LVGL host](preview.png)

Step through calendar months and open an entry by number. In Tracker, use F to locate another file format and R to focus the recording control before confirming it. In Calculator, use Up to recall the previous expression. Tab5 omits Calculator.

Select node data with 1–3. In Geocaching, 1–3 change the source, 4 opens the selected cache, 5 opens the hint, 6 and 7 jump to the ends. On the player, 0–3 seek to the beginning or a quarter boundary. The highlighted button indicates focus. The bar shows actual progress.

Use numbers to locate a network, a diagnostic field or an observed protocol. On a probe detail, 3 only focuses Review. In the theme browser, 1 and 2 focus the back and primary actions. Check the target again before pressing Enter.

## Edit this extension

The extension ID is `wasteland.rad09`. Each supported target has a complete data file. Edit its `layouts` and `alternate` separately. The version is in each JSON file. Keep it consistent across the project.

- [tdeck_full](profiles/tdeck_full/theme.json)
- [pager_compact_lr1121](profiles/pager_compact_lr1121/theme.json)
- [pager_compact_sx1262](profiles/pager_compact_sx1262/theme.json)
- [tab5_touch](profiles/tab5_touch/theme.json)
- [p4_tft_touch](profiles/p4_tft_touch/theme.json)
- [p4_amoled_touch](profiles/p4_amoled_touch/theme.json)

[Images](images/) contains all 40 original SD slots as editable PNGs. These were losslessly exported at the tested RGB565A8 precision. For example, [8](images/8.png) is Chat, [18](images/18.png) is the startup logo and [29](images/29.png) is the sky plot icon. Preserve each canvas size and alpha channel. The preview is a host capture and stays outside the package.

## Linux devices

The primary vertical list shows six rows on T-Display CM0 and uConsole and four on Cardputer Zero. Each source also defines its alternate layout.

- [T-Display CM0](linux/linux_t_display_cm0/theme.json)
- [uConsole](linux/linux_uconsole/theme.json)
- [Cardputer Zero](linux/linux_cardputer_zero/theme.json)

Run these commands from the repository root to check and sign a uConsole release. Use an authorized Ed25519 key outside the source tree. The filename includes the exact Linux profile.

```sh
python -B scripts/theme_linux.py check --profile linux_uconsole --source themes/community/wasteland.rad09/linux/linux_uconsole/theme.json
python -B scripts/theme_linux.py pack --profile linux_uconsole --source themes/community/wasteland.rad09/linux/linux_uconsole/theme.json --private-key "$PRIVATE_KEY" --out .codex-build/wasteland.rad09-linux
```

## Check and pack for ESP

Run from the repository root with Python 3.10+, cryptography and Pillow. The check uses a disposable key and never installs anything on hardware.

```sh
python -B scripts/theme_author.py check themes/community/wasteland.rad09 --require-all-images
```

For a signed offline release use an authorized key outside the checkout. This example builds one target. Change both profile arguments together for another board.

```sh
python -B scripts/theme_bundle.py pack --profile tdeck_full --source themes/community/wasteland.rad09/profiles/tdeck_full/theme.json --images themes/community/wasteland.rad09/images --private-key "$PRIVATE_KEY" --out .codex-build/wasteland.rad09-release
```

Follow the [offer, installation and removal instructions](../README.md#install-and-remove). See [the author contract](../../DESIGN.md) for the matching API 3.2 reader. These source examples carry no signing credentials or hardware qualification.
