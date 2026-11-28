# Device usernames and protocol announcement names

Empty raw `node_name` and `short_name` values represent names the user has not
set. Presentation derives `TM-%04X` and the compact short ID through the existing
shared identity policy. Reticulum adapters receive raw names so their existing
announcement builder can apply `Anonymous Peer`. Other adapters receive the
effective device names. A configured name remains unchanged, including an
explicit `Anonymous Peer`, a `TM-xxxx` name or UTF-8 text.

Linux no longer seeds composition titles or factory labels into raw user fields.
The legacy composition default-name options do not establish user intent. Profile
name dialogs start recording change events after text/IME/focus initialization.
Saving an untouched derived label, closing the dialog or editing an unrelated
setting does not make that label an explicit name. Actual editing records intent
even if deleting/retyping ends with the same text. Clearing a custom name restores
the derived presentation.

There is no configuration layout change or guessed migration of saved factory
names. Existing nonempty names are retained because their origin is unknown.

Run the focused host checks from the repository root on Linux with g++ available:

```sh
python3 tests/user_identity_policy/run_test.py
python3 tests/user_identity_policy/run_packet_test.py
```

The first command compiles the real shared identity implementation and complete
method extracts for Linux seeding, local identity synchronization and facade
presentation, plus Arduino ESP presentation and adapter application. Receiver
fixtures model configuration, adapter and contact ports. They cover fresh names,
copying saved raw configuration into a restarted receiver, protocol selection,
cleared names, retained legacy/custom names, UTF-8 and bounded output. This is
not a SQLite durability test, a complete application initialization/protocol
switch test, an executed LVGL dialog or an ESP target build.

The second command builds the actual SQLite-backed Reticulum identity, native
announcement builder and signing/packet implementation with ASan and UBSan on
all C and C++ units. It generates delivery and telephony packets for the default
and four saved/custom names. Using the pinned offline oracle environment with
RNS 1.6.0, LXMF 1.3.0 and cryptography 46.0.6, run:

```sh
python tests/user_identity_policy/check_packets.py
```

The oracle validates signatures, destination binding and decoded display names.
No test opens a network interface or measures a full worker, physical radio,
announcement pressure or public traffic. Reports, generated method extracts,
compiler commands and native outputs are retained under
`.codex-build/user-identity-policy/` for review.

For real textarea event checks, a matching existing native LVGL build may be
provided without rebuilding or modifying that archive:

```sh
python3 tests/user_identity_policy/run_text_events.py --lvgl-build <native-build-root>
```

This compiles the three complete production edit-tracking/decision functions
against the existing LVGL archive and runs real initialization, focus, cursor,
delete/retype, cancel/reopen, UTF-8 and clear events. Initialization really emits
value-change events, and registration after initialization keeps them from
recording user intent. The test checks the decision consumed by the Save handler;
it does not execute the complete Settings dialog or its config commit port.
The borrowed LVGL library retains its original instrumentation; only the new
driver is built with ASan/UBSan. Its binary hash and compiler flags are recorded.
The runner accepts both the existing `lvgl/lib` layout and Zero's
`managed_components/lvgl__lvgl/lib` layout. Make builds use their `flags.make`;
Ninja builds use the LVGL target's entry in `compile_commands.json`, produced
with `CMAKE_EXPORT_COMPILE_COMMANDS=ON`. An explicit `--compile-commands <file>`
also permits checking that interface against an existing archive. The runner
reuses the archive and never configures or rebuilds LVGL.
