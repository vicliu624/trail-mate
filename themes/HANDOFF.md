# ESP theme handoff

Base `d03cb1cf`. This branch includes the UI decoupling work, offline theme runtime, authoring tools, Term, previews and regression tests. The receiving integrator owns the merge and intent-level regression.

## Product checks

- Preserve the original UI as `builtin.default`, including navigation, focus, confirmation, input and business behavior. Keep permission checks, callbacks and hardware access in firmware. The user requires unchanged hardware budgets, including peak heap, stack, CPU, latency, power, internal storage and OTA headroom.
- For paired builds, verify the FFat factory theme first. A missing, incompatible or damaged SD theme must leave a usable factory UI. Invalid factory data must lead to firmware text recovery. Ordinary builds remain available. Never format an existing user volume.
- Compare the launcher, map controls, chat, settings, Extensions and paper screens in the [host gallery](index.html). Check actual replacement artwork across 39 icons and the logo, Term List and Grid, touch and keyboard navigation, and binary ink on Pro. The gallery contains captured examples. Re-render modified sources for visual acceptance.
- Filter by exact profile, compatible contract, signature and limits **before** counting, previewing or navigating in Extensions. With nine Term variants on one card, each simulated profile sees one. Add a T-Deck-only theme and only T-Deck should see two. Keep Pager radios, Pro models and P4 displays distinct. Physical Watch S3 has no SD menu.
- Install and update without changing the active release. Check **Extensions → Theme → Uninstalled**, installation, **Installed**, Previous/Next, explicit selection, restart, List/Grid, rollback, card loss and restoration of Default. Pro uses **Theme → Installed → Apply**.

## Author contract and reproduction

Use the [SDK](../tests/theme_sdk/README.md), [layout guide](layouts/README.md) and [packaging commands](README.md). Copy the exact profile JSON, assign a unique ID and version, and cover every required route for each supported profile. Allow ten tokens, approved groups and action pairs, and optional numbered RGB565A8 images. Omitted images inherit Term artwork. Use `pack` for independent releases. The host validates and installs signed data. A compatible new theme must work without rebuilding firmware. Keep private keys outside the checkout and card.

From the repository root on Linux use Python 3.10+, cryptography, C++17, CMake, Ninja, OpenSSL and mbedTLS development headers. Set `LVGL` to the LVGL 9.4 source directory.

```sh
python3 -B scripts/theme_sdk.py --out .codex-build/theme-sdk
python3 -B scripts/theme_sdk.py --verify .codex-build/theme-sdk
python3 -B tests/esp_ui_catalog/check.py
python3 -B -m unittest discover -s tests/theme_bundle
python3 -B -m unittest discover -s tests/theme_sdk
python3 -B tests/theme_store/check.py
python3 -B tests/theme_integration/check.py --signed --lvgl-dir "$LVGL" --build .codex-build/theme-integration
python3 -B tests/theme_integration/shared_card.py --lvgl-dir "$LVGL" --build .codex-build/theme-integration
```

## Integration risks and limits

- Preserve APRS conversation keys and queued callback cleanup. Compile with `TRAIL_MATE_LINUX_APRS` enabled. Keep both navigation dialog tests covering repeated teardown and keypad restoration, plus M dismissal and textarea input. Recheck focus on nested overlays.
- [Chapter 20](../docs/locales/zh-Hans/ui-theme-extension/20-分环境主题库与资源验收.md) compares six linked PlatformIO pairs and three ESP-IDF UI object sets against `377392f5`. Repeat measurements on the integrated revision. P4 full linking remains blocked by LXMF dependencies. AMOLED also hit a Wi-Fi storage warning treated as an error. Legacy 16 KiB FFat clusters can exceed the Pro savings. Static figures cannot establish runtime parity.
- The user deferred flashing, nine-board measurements, real power cuts and media removal, production signing and remote distribution. Do not claim release readiness. Image conversion, live author preview and a public submission service remain outside the delivered offline tools.
