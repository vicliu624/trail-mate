# Grove Quest

A warm paper palette and pixel artwork accompany a paged launcher. Choose inbox tabs by read state, select a contact by its visible number and remember a separate option in each settings category.

![T-Deck primary launcher in the LVGL host](preview.png)

Move through the agenda a week at a time and choose a day with 1–7. Browse two columns of tracks. In Calculator, press B to change the available tools without disturbing the number keys. Tab5 omits Calculator.

Browse three pages of node information, keep the current cell when turning a four-site cache page, and open the track shelf with Q. Moving around the shelf must leave playback alone until a track is confirmed.

Move through network results four at a time with [ and ]. Use the probe cards to compare evidence with profile parameters. In the theme browser, page through the candidate, next boot and layout before selecting a control. Approval starts on Cancel.

## Edit this extension

The extension ID is `grove.quest`. Each supported target has a complete data file. Edit its `layouts` and `alternate` separately. The version is in each JSON file. Keep it consistent across the project.

- [tdeck_full](profiles/tdeck_full/theme.json)
- [pager_compact_lr1121](profiles/pager_compact_lr1121/theme.json)
- [pager_compact_sx1262](profiles/pager_compact_sx1262/theme.json)
- [tab5_touch](profiles/tab5_touch/theme.json)
- [p4_tft_touch](profiles/p4_tft_touch/theme.json)
- [p4_amoled_touch](profiles/p4_amoled_touch/theme.json)

[Images](images/) contains all 40 original SD slots as editable PNGs. These were losslessly exported at the tested RGB565A8 precision. For example, [8](images/8.png) is Chat, [18](images/18.png) is the startup logo and [29](images/29.png) is the sky plot icon. Preserve each canvas size and alpha channel. The preview is a host capture and stays outside the package.

## Linux devices

The primary paged menu shows 3×2 on T-Display CM0, 4×2 on uConsole and 3×2 on Cardputer Zero. Each source also defines its alternate layout.

- [T-Display CM0](linux/linux_t_display_cm0/theme.json)
- [uConsole](linux/linux_uconsole/theme.json)
- [Cardputer Zero](linux/linux_cardputer_zero/theme.json)

Run these commands from the repository root to check and sign a uConsole release. Use an authorized Ed25519 key outside the source tree. The filename includes the exact Linux profile.

```sh
python -B scripts/theme_linux.py check --profile linux_uconsole --source themes/community/grove.quest/linux/linux_uconsole/theme.json
python -B scripts/theme_linux.py pack --profile linux_uconsole --source themes/community/grove.quest/linux/linux_uconsole/theme.json --private-key "$PRIVATE_KEY" --out .codex-build/grove.quest-linux
```

## Check and pack for ESP

Run from the repository root with Python 3.10+, cryptography and Pillow. The check uses a disposable key and never installs anything on hardware.

```sh
python -B scripts/theme_author.py check themes/community/grove.quest --require-all-images
```

For a signed offline release use an authorized key outside the checkout. This example builds one target. Change both profile arguments together for another board.

```sh
python -B scripts/theme_bundle.py pack --profile tdeck_full --source themes/community/grove.quest/profiles/tdeck_full/theme.json --images themes/community/grove.quest/images --private-key "$PRIVATE_KEY" --out .codex-build/grove.quest-release
```

Follow the [offer, installation and removal instructions](../README.md#install-and-remove). See [the author contract](../../DESIGN.md) for the matching API 3.2 reader. These source examples carry no signing credentials or hardware qualification.
