# Term for Linux

The console appearance uses the shared Term artwork generator and its 40 numbered icon slots. Edit the palette, layout and alternate view independently on each device. A full set of PNGs in `themes/official/trailmate.term/images/` overrides the generated icons.

The primary grid shows 4×3 on T-Display CM0, 6×3 on uConsole and 4×2 on Cardputer Zero. Each source also defines its alternate layout.

- [T-Display CM0](linux_t_display_cm0/theme.json)
- [uConsole](linux_uconsole/theme.json)
- [Cardputer Zero](linux_cardputer_zero/theme.json)

Run these commands from the repository root to check and sign a uConsole release. Use an authorized Ed25519 key outside the source tree. The filename includes the exact Linux profile.

```sh
python -B scripts/theme_linux.py check --profile linux_uconsole --source themes/official/trailmate.term/linux/linux_uconsole/theme.json
python -B scripts/theme_linux.py pack --profile linux_uconsole --source themes/official/trailmate.term/linux/linux_uconsole/theme.json --private-key "$PRIVATE_KEY" --out .codex-build/trailmate.term-linux
```
