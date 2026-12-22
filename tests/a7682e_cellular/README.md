# T-Deck Pro A7682E host tests

Run from the repository root with CMake, CTest and a C++17 compiler.

```sh
cmake -S tests/a7682e_cellular -B .codex-build/a7682e-cellular
cmake --build .codex-build/a7682e-cellular --config Debug
ctest --test-dir .codex-build/a7682e-cellular -C Debug --output-on-failure
```

Each runtime scenario starts a fresh process. The test links the production
modem runtime, screen adapter and board profile. An in-memory UART supplies
responses and unsolicited events. A simulated settings store, board clock
and virtual millisecond counter let tests exercise cold starts, persistence
errors and timeouts through `tick()`. No serial port, SIM or carrier account
is required.

## Coverage

| Area | Checks |
| --- | --- |
| Registration and calls | Late LTE and IMS registration, SIM changes, incoming and outgoing calls, call-list polling, call history, microphone mute and cleanup after hang-up |
| Blocked callers | Exact number matching, equivalent Chinese mobile number formats, caller ID before automatic answering, call rejection while SMS has the UART and persisted list validation |
| SMS | Direct and stored PDUs, split input, prompts, submission references, timeouts, invalid input and protection against automatic resend |
| Inbox | Receive six messages, read the newest five through the screen adapter and send a reply through the same interface |
| Time | Explicit and automatic checks, valid and malformed clock reports, failed writes, GNSS precedence, time-zone preferences and network provenance |
| Mobile data | Default-on behavior, opt-out, context 1 activation and verification, retry after errors and continuing calls and SMS with app data disabled |
| Power | Persisted 4G opt-out, airplane override on cold boot, failed preference writes, shutdown during submission and recovery from a lost modem |

### Voicemail

The mailbox tests exercise opt-in operation and each supported answer
delay. They check the greeting file on the module, transfer of the embedded
AMR data when needed and behavior when preparation fails. Manual answering,
rejection, blocked callers and calls ending before the delay are separate
cases.

The unattended path must mute the local microphone before answering.
The remote greeting must finish before caller audio capture begins.
The tests require `AT+CREC=2` even when the modem also advertises a mixed
audio path. They exercise the caller hanging up, the one-minute cutoff,
failed capture, unmuting, saved caller and time metadata, local playback
and confirmed file deletion.

### Standalone checks

- `sms_pdu` uses fixed GSM 7-bit and UCS-2 vectors, service center overrides,
  size limits, multipart headers and malformed input.
- `network_clock` checks UTC conversion, quarter-hour offsets, calendar
  boundaries, timestamp range and clock-source policy.
- `airplane_pcm512a` verifies that the audio-only variant has no dependency
  on the cellular airplane setting.

## Device acceptance

The [LVGL tests](../a7682e_cellular_ui/README.md) exercise the screen and
keyboard paths separately. Host tests cannot verify the actual microphone,
speaker, remote greeting, audible message content, e-paper waveform, carrier
delivery or radio emissions. Follow the
[device checks](../../docs/targets/tdeck_pro_a7682e_cellular.md#verify-the-workflow)
with a compatible SIM and an agreed test number. A message reference and
final `OK` establish submission. Confirm delivery on the recipient's phone.
