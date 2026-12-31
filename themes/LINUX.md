# Linux theme extensions

The same editable projects supply Linux and ESP art. Build a separate signed `.tmtl` file for each Linux device. The application includes a default appearance for first boot and recovery. It never needs a private key. An author can use JSON, PNGs and the command line alone.

| Device | Signed profile | App | Initial size |
| --- | --- | --- | --- |
| T-Display CM0 | `linux_t_display_cm0` | Desktop LVGL, [device.conf](../boards/t_display_cm0/device.conf) | 1232 × 568 |
| uConsole | `linux_uconsole` | Desktop LVGL with [device.conf](../boards/uconsole/device.conf) or the dedicated uConsole canvas | 1024 × 576 |
| Cardputer Zero | `linux_cardputer_zero` | Zero Wayland or framebuffer app | 320 × 170 |

Desktop LVGL reads `theme_target` from the board configuration. Set it explicitly if migrating an old configuration. An absent value keeps the compiled default and exposes no package catalog. Dedicated applications select their own target. Window size, UX pack and filename cannot grant compatibility. Both uConsole frontends share installations but have different page inventories. A layout entry does not enable a missing application.

## Try the existing library

Build the chosen Linux app with OpenSSL development headers. Its CMake project also builds `trailmate-theme`. On a development machine with Python 3.10+, Pillow and cryptography, run from the repository root with a **new** test home. Keep the same environment for all commands and app restarts.

```sh
export TRAIL_MATE_THEME_HOME="$(mktemp -d)"
python3 -B tests/theme_linux/prepare.py "$TRAIL_MATE_THEME_HOME"
profile=linux_uconsole
trailmate-theme --profile "$profile" list
```

The fixture generates a fresh signing key in memory, writes only its public part and offers four packages per target. Never provision this test key on release machines. To test a different target, use the matching app and board configuration.

| Example project | Launcher A | Map | Sky plot | Inbox |
| --- | --- | --- | --- | --- |
| [Term](official/trailmate.term/linux/) | Grid | Console controls | Console sky | Console |
| [Bluegum Picnic](community/bluegum.picnic/linux/) | Rail | Floating controls | Inspect | Preview |
| [Grove Quest](community/grove.quest/linux/) | Pages | Palette | Scope | Tiles |
| [Wasteland RAD-09](community/wasteland.rad09/linux/) | List | Rail | Signals | Ledger |

These are author choices for the shared UI. The dedicated uConsole canvas maps the choices onto its own workspaces. Dispatch 950 remains exclusive to Pager.

Open **Extensions → Theme → Uninstalled** in shared LVGL, or **Extensions → Themes → Uninstalled** in the dedicated uConsole shell. Install a compatible offer, open **Installed**, select layout A or B, confirm and restart. To remove a protected release, restore the default, restart and uninstall. An offer remains available after uninstall. The CLI uses the same library and is useful for automated tests.

```sh
trailmate-theme --profile "$profile" install trailmate.term@3.0.0
trailmate-theme --profile "$profile" activate trailmate.term@3.0.0 alternate
trailmate-theme --profile "$profile" status
trailmate-theme --profile "$profile" restore
trailmate-theme --profile "$profile" remove trailmate.term@3.0.0
```

Each invocation starts a new process. Status reports what a fresh launch loads. A running application retains its resources and a shared file lock until it exits. The next and previous choices are also protected. A missing or invalid key, file, selection or signature leads to the compiled default. Use `restore` to reset a damaged selection. Quarantine a corrupt installed file manually with the app stopped before reinstalling the same release.

## Author and distribute a package

```sh
python3 -B scripts/theme_linux.py sdk --out /tmp/target-contract.json
python3 -B scripts/theme_linux.py init --id ridge.night --menu rail --out /tmp/ridge
profile=linux_uconsole
src="/tmp/ridge/linux/$profile/theme.json"
python3 -B scripts/theme_linux.py check --profile "$profile" --source "$src"
python3 -B scripts/theme_linux.py pack --profile "$profile" --source "$src" --private-key "$PRIVATE_KEY" --out /tmp/offers
pkg="/tmp/offers/ridge.night-1.0.0-$profile.tmtl"
python3 -B scripts/theme_linux.py verify --profile "$profile" --package "$pkg" --public-key "$PUBLIC_KEY"
```

`init` defaults to all three targets. Repeat `--profile` to request a subset. Keep the output directories fresh. Provide the SDK export, generated project, [field guide](DESIGN.md) and one example to an AI author. Preserve every required route, fixed control, input action, warning and fallback. Decide both launcher variants, icon art, spacing, focus, pressed and disabled visibility and per-route interaction independently for each target. Check the 320 × 170 screen first. Reuse `images/1.png` through `40.png` in the project root with the exported dimensions. Custom appearance requires a full set and permits an optional 64 × 64 `hero.png`. Console and native have defaults. Use a new version for changed content. The reserved `builtin.` prefix cannot be signed as an external package.

The signing operator supplies the Ed25519 private PEM outside the checkout. Provision the corresponding verified public PEM separately as `trusted.pem` in the **target user's** theme home. Only a trusted operator should change this file. The app does not fetch keys or trust keys bundled by authors. Use an absolute `TRAIL_MATE_THEME_HOME` or the default `${XDG_DATA_HOME:-$HOME/.local/share}/trailmate/themes`. Transfer the signed file to the device and run the following as that user.

```sh
trailmate-theme --profile "$profile" offer "$pkg"
trailmate-theme --profile "$profile" list
```

The catalog reads the first 256 directory entries per folder under `<home>/<profile>/{available,installed}`. Keep these folders dedicated to releases. Offers and installed entries are independent files. The canonical name is `<id>-<version>-<profile>.tmtl`. The outer TMLX v1 header is 72 bytes, little-endian `<4sBBH48s16s` with magic, version, device number (1/2/3 in table order), layout length, zero-padded ID and version. The signature covers this header, a TMTB slice of up to 16 KiB and 40 RGB565A8 images with 12-byte headers. The final 64 bytes are the Ed25519 signature. Layout families 8, 8 and 1 share existing route tables only. No ESP archive, FFat image, script or native plugin is loaded. The selection pins the exact file digest. The active package stays in memory, with temporary candidate reads during browsing and changes.

## Reproduce the storage tests

```sh
python3 -B -m unittest discover -s tests/theme_linux
cmake -S tests/theme_linux -B .codex-build/linux-themes/core -DTHEME_TEST_MEDIA="$TRAIL_MATE_THEME_HOME"
cmake --build .codex-build/linux-themes/core
ctest --test-dir .codex-build/linux-themes/core --output-on-failure
```

Use unmodified offers from `prepare.py`. The tests create private copies, exercise both variants and reject renamed foreign packages, tampering and changes after review. These checks do not measure physical panel behavior, power or input latency.
