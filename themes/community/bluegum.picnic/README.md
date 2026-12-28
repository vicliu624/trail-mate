# Bluegum Picnic

An illustrated outdoor theme with pale blue surfaces, apricot focus and a single horizontal launcher rail. Read the selected message in place, step through unread threads with N and preview a settings category before committing to it.

![T-Deck primary launcher in the LVGL host](preview.png)

Try the daily agenda on a date with no entries. Step forward to the next date. In Tracker, inspect a single file with I. In Calculator, enter 12+3 and check the preview before committing it. Tab5 omits Calculator.

On the node map, alternate between the radio summary and coordinates with I and P. Use C to read a cache hint directly and Escape to return to that site. During playback, [ and ] move ten seconds per press.

Compare a protocol observation in place, then tap it again to open the details. In Settings, use S to jump back to the saved choice without applying the focused value. In the theme browser, I switches the information pane and A focuses the action. Check the boot plan before confirming.

## Edit this extension

The extension ID is `bluegum.picnic`. Each supported target has a complete data file. Edit its `layouts` and `alternate` separately. The version is in each JSON file. Keep it consistent across the project.

- [tdeck_full](profiles/tdeck_full/theme.json)
- [pager_compact_lr1121](profiles/pager_compact_lr1121/theme.json)
- [pager_compact_sx1262](profiles/pager_compact_sx1262/theme.json)
- [tab5_touch](profiles/tab5_touch/theme.json)
- [p4_tft_touch](profiles/p4_tft_touch/theme.json)
- [p4_amoled_touch](profiles/p4_amoled_touch/theme.json)

[Images](images/) contains all 40 original SD slots as editable PNGs. These were losslessly exported at the tested RGB565A8 precision. For example, [8](images/8.png) is Chat, [18](images/18.png) is the startup logo and [29](images/29.png) is the sky plot icon. Preserve each canvas size and alpha channel. The preview is a host capture and stays outside the package.

## Linux devices

The primary horizontal rail shows five icons on T-Display CM0, six on uConsole and three on Cardputer Zero. Each source also defines its alternate layout.

- [T-Display CM0](linux/linux_t_display_cm0/theme.json)
- [uConsole](linux/linux_uconsole/theme.json)
- [Cardputer Zero](linux/linux_cardputer_zero/theme.json)

Run these commands from the repository root to check and sign a uConsole release. Use an authorized Ed25519 key outside the source tree. The filename includes the exact Linux profile.

```sh
python -B scripts/theme_linux.py check --profile linux_uconsole --source themes/community/bluegum.picnic/linux/linux_uconsole/theme.json
python -B scripts/theme_linux.py pack --profile linux_uconsole --source themes/community/bluegum.picnic/linux/linux_uconsole/theme.json --private-key "$PRIVATE_KEY" --out .codex-build/bluegum.picnic-linux
```

## Check and pack for ESP

Run from the repository root with Python 3.10+, cryptography and Pillow. The check uses a disposable key and never installs anything on hardware.

```sh
python -B scripts/theme_author.py check themes/community/bluegum.picnic --require-all-images
```

For a signed offline release use an authorized key outside the checkout. This example builds one target. Change both profile arguments together for another board.

```sh
python -B scripts/theme_bundle.py pack --profile tdeck_full --source themes/community/bluegum.picnic/profiles/tdeck_full/theme.json --images themes/community/bluegum.picnic/images --private-key "$PRIVATE_KEY" --out .codex-build/bluegum.picnic-release
```

Follow the [offer, installation and removal instructions](../README.md#install-and-remove). See [the author contract](../../DESIGN.md) for the matching API 3.2 reader. These source examples carry no signing credentials or hardware qualification.
