# App Shells

This directory contains platform-specific application shells.

An app shell is responsible for:

- startup and entrypoints
- feature composition
- selecting platform adapters
- build/runtime configuration

During the migration period, the root-level `platformio.ini` and current root build flow remain authoritative for the Arduino/PlatformIO targets.
The directories here define the target structure we are converging toward.

The Linux CMake project builds the following app shells.

- `apps/linux_cardputer_zero` owns the Cardputer Zero device targets, framebuffer
  and Wayland entry points, evdev input and the compact UX pack.
- `apps/linux_lvgl` builds the Linux desktop LVGL app using the shared Linux services.
- `apps/linux_sim_shell` runs simulator and developer tooling, including headless workflow tests.
- `apps/linux_uconsole_gtk` builds the GTK and SDL presenters on one desktop shell.

See [the communication entry points](../docs/specification/COMMUNICATION_ENTRY_POINTS.md)
for the target, service and UI boundaries.
