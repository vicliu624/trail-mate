# Community theme sources

Each folder is an independent, editable Trail Mate extension. Copy one folder to work on its art and layouts. The shared SDK and renderer live in this repository. The firmware does not scan source directories or embed all these examples in flash.

| Source project | Main menu | Compatible targets |
| --- | --- | --- |
| [Bluegum Picnic](bluegum.picnic/) | Horizontal illustrated rail | Six color profiles |
| [Grove Quest](grove.quest/) | Paged icon inventory | Six color profiles |
| [Wasteland RAD-09](wasteland.rad09/) | Vertical command list | Six color profiles |
| [Dispatch 950](dispatch.950/) | Eight-icon LCD tribute | Only Pager LR1121 and Pager SX1262 |

The six profiles cover T-Deck, both Pager radios, Tab5 and both P4 panels. The two Pager radio profiles are separate targets. Always use a matching package. [Default](../factory/builtin.default/) and [Term](../official/trailmate.term/) have their own source trees. See the [AI workflow](../README.md#create-a-theme-with-an-ai-assistant), [field reference](../DESIGN.md) and [Chinese guide](../../docs/locales/zh-Hans/ui-theme-extension/21-AI-制作第三方主题扩展.md).

Each example makes an explicit interaction choice for every available page that accepts one. The public contract also allows authors to omit an interaction to keep the original controls. Copying a folder does not change a bound profile. Check the target's `interaction_routes` in the SDK export before adapting the example to another board.

## Inspect different settings layouts

Compare `layouts` and `alternate` for `settings.option_detail` and `settings.wifi_scan`. Both slots keep the same shortcuts. The second slot independently chooses the arrangement. Each project has its own JSON and editable images.

| Project | Movement | Alternate options | Alternate networks |
| --- | --- | --- | --- |
| Bluegum Picnic | Return to the saved choice | Tiles | List |
| Grove Quest | Move by four | List | Saved reference |
| Wasteland RAD-09 | Jump by number | Saved reference | Tiles |
| Dispatch 950 | Move by four in options, jump by number in networks | List | Saved reference |

## Make a separate theme

1. Copy a whole project. Give the new folder and the `theme` field in every profile the same unique ID. Set one version across the profiles. Remove unsupported profiles. Use the SDK to create any additional profile.
2. Edit the profile JSON and the numbered PNGs under `images/`. A folder may also contain only compiled RGB565A8 resources instead of PNGs. Mixing formats in one image directory fails validation. The check and pack commands use the same converter.
3. Check each project with the command in its README. It covers every declared target. Compare both layout choices with real input on the matching host. Recheck any long labels and transitions when the underlying data changes.
4. To publish, use the pack command in the project README for each supported profile. Keep all credentials and generated releases outside the source project. Never add a firmware branch that recognizes a theme ID.

When all 40 numbered images are present, the check reports `"inherited_slots": []` and `"inherited_art": null`. For partial sets the report lists the missing slot numbers and their source. Use `--require-all-images` to reject missing slots before distribution.

## Install and remove

On a host, set `ARCHIVE` to the resulting signed TMT file, `PROFILE` to the exact target, `PUBLIC_KEY` to the matching trusted verification key and `CARD` to the mounted SD root. Back up the card before changing it.

```sh
python -B scripts/theme_bundle.py verify --profile "$PROFILE" --archive "$ARCHIVE" --public-key "$PUBLIC_KEY"
python -B scripts/theme_bundle.py offer --profile "$PROFILE" --archive "$ARCHIVE" --public-key "$PUBLIC_KEY" --sd "$CARD"
```

Insert the card in a compatible device. Open **Extensions → Theme → Uninstalled**, install the offered release, choose its layout and restart. The device filters offers before listing them. Switch to Default and restart before removing an active theme. Confirm removal in the same menu. The offline offer remains available for reinstallation. A host can reclaim the files with `uninstall` on the inactive archive. Copying source files or an unopened TMT onto a card does not register an offer.
