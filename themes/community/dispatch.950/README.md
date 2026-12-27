# Dispatch 950

A Pager-only tribute to the RIM 950. The green-grey background, monochrome artwork, horizontal row of eight icons and single title below the row suggest a reflective LCD. The alternate launcher uses a list. The device retains its real indicators and safe actions. Other applications can still use their native colors and controls. This is an interpretation, with original Trail Mate artwork and no historic device assets.

![Pager LR1121 primary launcher in the LVGL host](preview.png)

Use the daily agenda, the numbered track list and the calculator tool bank. Check focus and legibility with the Pager wheel and keyboard. R focuses the recording control. Pressing it alone must never start or stop recording.

Both Pager profiles select all 40 available interactions. The inbox uses the numbered unread list. Press the wheel on the conversation before turning it to read. Sky Plot starts with signal rows and opens the sky on confirmation. Node information changes by page. The device retains original colors for map data, artwork and some status elements.

The wheel browses the network list and numbered observations. Use the grouped reader for diagnostics and probe details. The theme browser opens on a split summary. Changing the boot choice opens a separate card review with Cancel focused.

## Edit this extension

The extension ID is `dispatch.950`. Each supported target has a complete data file. Edit its `layouts` and `alternate` separately. The version is in each JSON file. Keep it consistent across the project.

- [pager_compact_lr1121](profiles/pager_compact_lr1121/theme.json)
- [pager_compact_sx1262](profiles/pager_compact_sx1262/theme.json)

[Images](images/) contains all 40 original SD slots as editable PNGs. These were losslessly exported at the tested RGB565A8 precision. For example, [8](images/8.png) is Chat, [18](images/18.png) is the startup logo and [29](images/29.png) is the sky plot icon. Preserve each canvas size and alpha channel. The preview is a host capture and stays outside the package.

## Check and pack

Run from the repository root with Python 3.10+, cryptography and Pillow. The check uses a disposable key and never installs anything on hardware.

```sh
python -B scripts/theme_author.py check themes/community/dispatch.950 --require-all-images
```

For a signed offline release use an authorized key outside the checkout. This example builds one target. Change both profile arguments together for another board.

```sh
python -B scripts/theme_bundle.py pack --profile pager_compact_lr1121 --source themes/community/dispatch.950/profiles/pager_compact_lr1121/theme.json --images themes/community/dispatch.950/images --private-key "$PRIVATE_KEY" --out .codex-build/dispatch.950-release
```

Follow the [offer, installation and removal instructions](../README.md#install-and-remove). See [the author contract](../../DESIGN.md) for the matching API 3.2 reader. These source examples carry no signing credentials or hardware qualification.
