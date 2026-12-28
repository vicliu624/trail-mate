# Signed color theme comparison

This host test runs production LVGL views and the production theme reader with
the simulator's local application data. Each process reads a private copy of
the test media. The factory process starts without a card and inserts it after
boot. The other process starts with an active, signed SD release declaring
`"appearance":"native"`. Both processes use the same binary for that profile.

Use Linux, CMake, Ninja, a C++17 compiler with GNU linker wrapping, libpng,
mbedcrypto and the Python dependencies for the theme SDK. Run these commands
from the repository root. Use a fresh path for the generated test releases.

```sh
proof="$PWD/.codex-build/color-proof"
python3 tests/theme_parity/color/launcher.py prepare "$proof/media"
cmake -G Ninja -S tests/theme_parity/color -B "$proof/build" \
  -DPARITY_MEDIA="$proof/media"
cmake --build "$proof/build" --parallel 5 --target \
  tdeck_full_proof twatch_compact_proof pager_compact_sx1262_proof \
  pager_compact_lr1121_proof tab5_touch_proof p4_tft_touch_proof p4_amoled_touch_proof
python3 tests/theme_parity/color/compare.py --build "$proof/build" \
  --media "$proof/media" --out "$proof/frames"
python3 tests/theme_parity/color/lifecycle.py --build "$proof/build" \
  --media "$proof/media" --out "$proof/lifecycle"
python3 tests/theme_parity/color/launcher.py run --build "$proof/build" \
  --media "$proof/media" --out "$proof/launcher"
```

For local source dependencies, set `LVGL_SOURCE_DIR`, `NANOPB_SOURCE_DIR`
and `FETCHCONTENT_SOURCE_DIR_TRAILMATE_TMAP` at configuration time. The host
simulator uses LVGL 9.4. To narrow reproduction, build just the corresponding
target and add e.g. `--profiles tdeck_full --only 1 2 4` to `compare.py`.

The launcher preparation command calls the shared `prepare.py` and signs four
additional test packages with the same disposable key. It writes no private
key to disk. The launcher tests need only the `tdeck_full_proof` build target.
Use the same media directory when configuring the build and running the tests
so the firmware trust header matches all four releases.

## Same-palette regression

Use a fresh disposable media directory and build directory. The test issues
three signed packages with the same palette, launcher and icons. In the second
slot each package selects the next package's interactions. This isolates the
effect of each route's `interaction` setting from artwork and package identity.

```sh
python3 tests/theme_parity/color/interactions.py prepare "$proof/flow-media"
cmake -S tests/theme_parity/color -B "$proof/flow-build" -G Ninja \
  -DPARITY_MEDIA="$proof/flow-media"
cmake --build "$proof/flow-build" --target tdeck_full_proof
python3 tests/theme_parity/color/interactions.py run --build "$proof/flow-build" \
  --media "$proof/flow-media" --out "$proof/flow-frames"
```

Use an absolute path for `proof`. A build pinned to other media rejects these
packages. Each run needs a fresh output directory. The 246 cases cover T-Deck
keypad and pointer events, a populated inbox, long and failed messages,
settings movement, map tools and Sky Plot selection. The sky test also clears
and reorders the receiver snapshot. Check `interactions.json` and the per-step
PNGs. The same mode must match across both packages and slots, and each page
must have three distinct first frames. The chooser displays the active A/B
slot, so its three modes use an identical short release name on separate
cards and are compared inside each slot. Check that reading, changing
focus, canceling and dismissing the layout menu leave the saved boot
choice intact. The input checks additionally assert
focus moves, scroll offsets and view restoration on their respective paths.
The three field probes check masked diagnostics, cursor restoration, literal
digits, selection of actions, long SSIDs, validation and cancellation using
synthetic values. The test harness redacts the masked control and skips its
label when writing snapshots. USB tests simulate active, waiting, failed
and recovered storage. Walkie presses and releases the simulated PTT.
SSTV advances the sample clock during reception and checks the image,
progress, level and stopped state before leaving the control.

The 40 routes account for 240 cases. Six more cases use three additional
signed packages with only the category control enabled. The native option
list must match across all three before opening Menu, and the open selector
must produce three different frames. Test cancellation after a preview,
restoration by option identity, touch on a category and digit selection.

The inbox checks unread traversal and filtering, a new message that changes
the ordering, an empty unread queue and a refresh behind an open menu. The
touch action only selects or filters. A Pager also steps over the extra Back
stop before Menu. Contact probes add search, no results and an out-of-order
snapshot with a future observation. Team probes change the leader and retire
activity data. Network actions check the actual destination address. Extension
actions skip blocked packages, filter by type or compare archive sizes and
reopen the selected package by ID.

The nine directory and detail routes also exercise a populated contact list,
identity versus position, the native contact map, team summary and roster,
member removal cancellation, relay listings, a long network article and a
ten-entry extension catalog. The simulator supplies the same catalog on refresh.
The extension checks assert the initial Back focus, disabled installation of an
incompatible package and return to the original ID. They never perform an
install. Use the separate lifecycle test for the Theme entry in Extensions.

Chat and team editors count local send intents without a transmitter. Check
typing in the middle of a draft, opening actions, restoring the caret and
confirming exactly once. IME steps include pointer selection, Escape, outside
dismissal and ordinary numeric typing after closing the chooser. Check actual
symbol and emoji glyphs on the resulting images. The simulator needs MEMFS
and compressed font support for the same bundled fonts as firmware. Route
probes check layer history and unchanged map geometry with offline photo
placeholders. GPS steps keep the selected instrument across loss and recovery.

Tracker runs use GPX samples on disposable host storage. Only the host test
fixes the process number during recording start to make generated names
comparable between runs. Verify focus before activation and check one start
and one stop. Calculator probes check live evaluation, switching tools,
recall, AC and division by zero. Agenda probes start on January 31 of a leap
year. One forward step must land on February 1, 7 or 29 by mode. Check the
selection after closing details and cancelling date entry.

Node tests withdraw a fix and signal data while leaving stale numbers in the
source. Missing values must stay blank or show dashes. Zoom and close the
layer popup, then leave via the real input device. Native node captures also
test this exit path after writing the comparison buffer. The player uses
only a silent preview service. Check exact seek targets, browsing without
changing the current track, confirmation and paused position on return.
Geocaching exercises ten simulated locations including a short last page.
Verify the selected cache after leaving both a hint and a detail page.

### Pager keyboard and encoder

Use the same Linux toolchain with fresh absolute paths. The Pager test builds
separate signed packages for the two radio profiles. It covers all 40 opt-in routes
including the conversation, Sky Plot, map workspace, node summary,
music player, geocaching, protocol observations, settings choices, Wi-Fi networks and theme review
with three modes, two slots and both input devices.

```sh
python3 tests/theme_parity/color/pager_directories.py prepare "$proof/pager-media"
cmake -S tests/theme_parity/color -B "$proof/pager-build" -G Ninja \
  -DPARITY_MEDIA="$proof/pager-media"
cmake --build "$proof/pager-build" --target pager_compact_lr1121_proof pager_compact_sx1262_proof
python3 tests/theme_parity/color/pager_directories.py run --media "$proof/pager-media" \
  --build "$proof/pager-build" --out "$proof/pager-frames"
```

The 960 cases write `pager_directories.json` and per-step PNGs. Turning and
reversing the wheel must restore focus. Contacts also checks pressing, backing
out and returning to the original peer in editing mode. The two radios must
match for each mode and input sequence. Keyboard and wheel runs must agree
on the initial frame except for the category menu, where the keyboard first moves
to a different setting and the wheel starts on the open category selector. Other Pager pages require their own acceptance tests.

In the conversation, turn to Send and back before pressing to enter reading
mode. Verify older and newer messages by the actual scroll offset. Opening
the inbox menu must suppress the shortcut buttons even after new messages
arrive. Closing the menu must restore them.

## Isolate neighboring screens

Exercise USB, Walkie, SSTV, three text fields, both probe routes, both settings choices and three theme
selection routes individually. Each signed fixture opts into exactly one
route. Its sibling screens keep their native input. These 39 T-Deck cases
include canceling a staged change from the native preview and checking
that a custom preview alone preserves the original selection behavior.

```sh
python3 tests/theme_parity/color/isolated.py prepare "$proof/solo-media"
cmake -S tests/theme_parity/color -B "$proof/solo-build" -G Ninja \
  -DPARITY_MEDIA="$proof/solo-media"
cmake --build "$proof/solo-build" --target tdeck_full_proof
python3 tests/theme_parity/color/isolated.py run --media "$proof/solo-media" \
  --build "$proof/solo-build" --out "$proof/solo-frames"
```

## Cross presentation and input

Test the three `choice_layout` values against each of the three inputs for
settings options and Wi-Fi. The primary flow uses zero gap. The alternate
uses the reverse order and maximum gap with an independently rotated input
and view. All 180 sequences check focus, bounds, saved values, navigation
and return. The two Pager radios must match for every recorded step.

```sh
python3 tests/theme_parity/color/combinations.py prepare "$proof/cross-media"
cmake -S tests/theme_parity/color -B "$proof/cross-build" -G Ninja \
  -DPARITY_MEDIA="$proof/cross-media"
cmake --build "$proof/cross-build" --target tdeck_full_proof pager_compact_lr1121_proof pager_compact_sx1262_proof
python3 tests/theme_parity/color/combinations.py run --media "$proof/cross-media" \
  --build "$proof/cross-build" --out "$proof/cross-frames"
```

## Replay the community projects

Use Pillow, cryptography and fresh media. This suite reads each real source
project under `themes/community`. It signs the matching releases and records
the exact JSON used beside each archive. The runner installs and activates
each slot with its own temporary card. It checks identity and version, takes
the declared mode from the resolved page and replays production input.
The directory names never select a rendering mode. The same interaction on
the same theme and slot must produce equal frames across the Pager radios.

```sh
python3 tests/theme_parity/color/community.py prepare "$proof/project-media"
cmake -S tests/theme_parity/color -B "$proof/project-build" -G Ninja \
  -DPARITY_MEDIA="$proof/project-media"
cmake --build "$proof/project-build" --target tdeck_full_proof pager_compact_lr1121_proof pager_compact_sx1262_proof
python3 tests/theme_parity/color/community.py run --media "$proof/project-media" \
  --build "$proof/project-build" --out "$proof/project-frames"
```

The current four examples produce 240 T-Deck sequences and 640 per Pager
profile. `projects.json` records 1,520 sequences with SHA-256 digests and
`package`, `slot`, `route`, `interaction` and `device`. For a focused run
supply `--profiles` with one or more of the three input test targets.
The separate `runtime.py` command covers storage and installation for all
targets and `compare.py` covers native reproduction on the six color targets.

## Results

In the six custom color profiles the full run checks 437 pairs across 60
distinct route contracts. T-Deck and each Pager have 73 pairs, Tab5 has 70
and each P4 panel has 74. A full run fails on a missing implemented route.
Use `--only` for a focused run. Watch uses a separate compact shell and editor.
These counts describe selected states and include shared views.

The shell fixtures use actual production widgets with simulated inputs.
Splash, saver, notification, progress, pairing and incoming call run over
the launcher. No phone or radio is involved. The IME fixture supplies an
English draft and opens the built-in symbol picker without sending. The
three Toast cases exercise the widget directly, check its position and keep
focus on the launcher. Busy and Ping use the foreground presenter without
starting a storage job or sending a packet.

- `observations.json` contains the profile, SDK route, state, dimensions,
  SHA-256 of the complete RGB565 buffers and the pixel difference count.
  The relative `path` field points to the two PNG files and process logs.
- A route lookup trace checks which page adapters ran. Fixed navigation
  exercises the launcher and its shortcut overlay. Watch chat lookups pass
  through the production profile remapping.
- The active theme name changes in the Extensions UI. The test records the
  full original frames, checks all differences against the actual bounds
  of the active label, then renders an additional control with the same
  title in both processes. This control must match byte for byte.
- `errors.json` records failed acquisitions. `unreached.json` lists routes
  outside the observed set, including the separate compact shell tests.
  The color implementations stop recording and control USB directly. They
  have no standalone views for the reserved `tracker.confirm_stop` and
  `usb_storage.confirm` entries.
- `lifecycle.py` starts with a single signed offer on a fresh card and taps
  actual T-Deck menu controls. Three process launches cover installation,
  cancellation, activation after restart, returning to Default and removing
  the installed entry. It verifies persisted state and retained release files,
  and writes transition PNGs and a `lifecycle.json` receipt.
- `launcher.py run` checks primary rail and pages layouts and an alternate
  list layout on fresh signed cards. The LVGL keypad moves through all 15
  controls, exercises edge jumps and wraps, and checks the partial last page.
  Three- and four-column pages exercise vertical wrapping in every column,
  including the shorter rightmost column in the four-column case.
  Enter opens Sky Plot and Escape returns to the selected launcher item.
  A touch on Sky Plot while Map is selected must open Sky Plot. After Escape
  restores focus, repeated swipes must expose the final control in full.
  Each case writes nine PNGs and an `events.log`. The combined `launcher.json`
  includes package names, slots and frame hashes.
  Linux keypad dispatch includes the Pager focus preparation hook. This also
  checks that the hook leaves launcher scroll positions under menu control.

These tests cover the named simulator states. They use demo services,
including demo location and radio observations. They do not measure device
RAM, timing, storage throughput, input drivers or power. The Watch removable
media fixture is a host-only exercise.
