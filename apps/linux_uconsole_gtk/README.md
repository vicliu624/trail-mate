# `apps/linux_uconsole_gtk`

Role = product app shell / target app shell.

`apps/linux_uconsole_gtk` is the future Linux uConsole/AIO2 GTK product app
shell baseline.

It is not a CMake build entrypoint directory. Phase 8 Correction adds a minimal
CMake target and smoke test so the app shell is executable without pulling in
the transitional GTK implementation root.

```text
Build Entrypoint invokes.
App Shell composes.
Target chooses.
Board describes.
UX Pack presents.
```

## Build Entrypoint

Build entrypoint = `builds/linux_cmake`

Removed root history is documented only in
`docs/archive/REMOVED_LEGACY_ROOTS.md`.

## Future Responsibilities

May:

- select Linux uConsole target profile
- select board/device package
- select GTK or desktop UX profile
- invoke product composition
- hand off to runtime facade

Must not:

- own build host files
- own CMake project mechanics
- define board facts
- implement HAL details
- implement screen internals
- assemble Chat/Map/GPS runtime directly in build wrapper

## Thin App Shell Entrypoint

Current source:

- `src/linux_uconsole_gtk_app_shell.h`
- `src/linux_uconsole_gtk_app_shell.cpp`
- `tests/linux_uconsole_gtk_app_shell_smoke.cpp`

```text
target_id = uconsole
ux_pack_id = uconsole_desktop
```

## Desktop themes

The GTK and SDL windows use the same uConsole canvas. The shell reads signed
`linux_uconsole` releases from the [Linux theme library](../../themes/README.md).
Use **E** from Overview to open Extensions. Use the arrows or Tab to move,
Enter to choose a package or action, and Escape to cancel a confirmation.
Installing a package makes it available for activation. Choose its main or
alternate layout, confirm and restart the application. To remove an active
theme, restore the built-in theme, restart, then select Uninstall. Uninstall
retains the original offline installation package.

With a themed launcher, arrows move between entries and cross pages. Escape
returns to Overview. **G** opens the sky plot. When a theme requests a sky
plot interaction, arrows inspect individual satellites, cycle constellations
or change the minimum SNR in steps of ten. Enter clears the filter. **M**
opens the map, where **Q** and **E** change zoom. Map tiles retain their
source imagery while the theme controls the surrounding tools and panels.

### Canvas regression

From the repository root, use an empty directory for freshly signed test media.
The keyboard test copies it into temporary storage and runs desktop services
in demo mode. It exercises cancellation, installation, both layouts, recovery
and removal across application launches. The test uses the production LVGL
canvas and requires no display server. GTK4 development libraries additionally
enable the GTK application and the workspace tests.

```sh
python3 tests/theme_linux/prepare.py /tmp/trailmate-uconsole-test-media
cmake -S apps/linux_uconsole_gtk -B build/uconsole-theme \
  -DTRAIL_MATE_UCONSOLE_BUILD_CANVAS_TESTS=ON \
  -DTRAIL_MATE_UCONSOLE_THEME_FIXTURES=/tmp/trailmate-uconsole-test-media
cmake --build build/uconsole-theme
ctest --test-dir build/uconsole-theme --output-on-failure
```
