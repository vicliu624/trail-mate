# uConsole shared Linux application

uConsole uses the T-Display-CM0 application in `apps/linux_lvgl`, its
`t_display_p4_touch` UX pack and the same Linux services. The launcher widget
dock is disabled and the existing icon grid uses the available width. The
shared pages, theme and navigation are retained.
It opens as a normal, resizable 1024x576 desktop window in the active Wayland/X11
session, with window controls provided by the desktop. Fullscreen is not the
default. Resizing updates the LVGL canvas to fill the window client area, so
maximizing does not add letterboxing or distort text and icons. The launcher's
clock/radio/battery status strip is hidden; the native window titlebar and
page-specific navigation remain available.
The device profile excludes Walkie Talkie, SSTV, Calculator and Music from both
the launcher and application routing. CM0's catalog remains unchanged. Media
support is retained for shared notification and voice infrastructure.
The launcher footer exposes clickable direction, Open and Help keys. The
physical arrow keys navigate the same grid, Enter opens the selected application,
and H opens context help.
Place search prioritizes exact and prefix name matches before substring-only
matches, then uses distance within the same match class. Nearby segments of a
long road therefore cannot crowd out a matching county or place name.
uConsole uses desktop control metrics: 26-pixel standard buttons, 30-pixel list
rows, 14-pixel body text and compact spacing. Large touch hitboxes and the
software keyboard are disabled; the shared CM0 touch profile keeps its defaults.
Page headers retain their title/back navigation without a clock or help hint.
The clickable `H Help` entry belongs to the bottom action bar, including pages
with their own layouts such as Sky Plot, Agenda and Geocaching.

Build natively on the ARM64 device:

```sh
cmake -S apps/linux_lvgl -B .codex-build/uconsole -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
  -DTRAIL_MATE_LINUX_ENABLE_LR2021=OFF \
  -DTRAIL_MATE_LINUX_DASHBOARD_WIDGETS=OFF \
  -DTRAIL_MATE_TMAP_PRODUCER_DIR=/path/to/published/linux-arm64 \
  -DTRAIL_MATE_LINUX_DEB=ON \
  -DTRAIL_MATE_LINUX_DEVICE_CONFIG="$PWD/boards/uconsole/package.cmake"
cmake --build .codex-build/uconsole --target trailmate-linux trailmate-linux-audio-probe --parallel 2
cpack --config .codex-build/uconsole/CPackConfig.cmake -G DEB
```

The profile binds AIO2 SX1262 to SPI1.0 and GPIO16/25/24/26. GNSS uses
`/dev/ttyS0` at 9600 baud with GPIO27 power control. The USB CDC keyboard/control
port is not a GNSS receiver. Hardware readiness and satellite fix remain
runtime facts. LR2021-specific FM/1seg functions are unavailable on SX1262.
Make TMAP packages require the pinned, self-contained ARM64 producer directory;
the application package installs it and depends on `osmium-tool`. Install the
optional `trailmate-linux-fonts` package for Chinese place names and other CJK
content. Its content-font fallback works with the English application interface.

The Debian package replaces the previous `trailmate-uconsole` package and its
desktop launcher. User state is retained; no desktop session or driver is
replaced. Common application data follows the CM0 application's XDG paths.
