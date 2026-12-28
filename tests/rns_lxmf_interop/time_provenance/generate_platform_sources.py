"""Extract whole platform time entry methods; never rewrite their bodies."""
import hashlib
import json
from pathlib import Path
import re
import sys

root, build = (Path(value).resolve() for value in sys.argv[1:])
specs = {
    'board': ('platform/esp/boards/src/board_runtime.cpp', ['bool applySystemTimeAndSyncBoardRtc(']),
    'p4_dispatch': ('boards/t_display_p4/include/boards/t_display_p4/platform_esp_board_runtime.h', ['inline bool applySystemTimeAndSyncBoardRtc(']),
    'tab5_dispatch': ('boards/tab5/include/boards/tab5/platform_esp_board_runtime.h', ['inline bool applySystemTimeAndSyncBoardRtc(']),
    'p4': ('boards/t_display_p4/src/rtc_runtime.cpp', ['bool is_valid_epoch(', 'bool apply_system_time(', 'bool apply_system_time_and_sync_rtc(', 'bool sync_system_time_from_hardware_rtc(']),
    'tab5': ('boards/tab5/src/rtc_runtime.cpp', ['bool is_valid_epoch(', 'bool apply_system_time(', 'bool apply_system_time_and_sync_rtc(', 'bool sync_system_time_from_hardware_rtc(']),
    'arduino_manual': ('platform/esp/arduino_common/src/platform_ui_time_runtime.cpp', ['bool is_valid_epoch(', 'bool set_utc_time(']),
    'idf_manual': ('platform/esp/idf_common/src/platform_ui_time_runtime.cpp', ['bool is_valid_epoch(', 'bool set_utc_time(']),
    'linux_manual': ('platform/linux/common/src/platform/ui/time_runtime.cpp', ['bool set_utc_time(']),
    'app': ('platform/esp/arduino_common/src/app_context_time_sync.cpp', ['bool AppContext::syncCurrentEpochSeconds(']),
    'host': ('platform/esp/arduino_common/src/hostlink/hostlink_config_service.cpp', ['bool set_time_epoch(']),
    'pager': ('boards/tlora_pager/src/tlora_pager_board.cpp', ['void persistObservedUtc(', 'bool TLoRaPagerBoard::syncTimeFromGPS(']),
    'tdeck': ('boards/tdeck/src/tdeck_board.cpp', ['bool TDeckBoard::syncTimeFromGPS(']),
    'tdeck_pro': ('boards/tdeck_pro/src/tdeck_pro_board.cpp', ['bool TDeckProBoard::syncTimeFromGPS(']),
    'wio': ('platform/esp/wio_tracker_l2/src/wio_tracker_l2_board.cpp', ['bool WioTrackerL2Board::syncTimeFromGPS(']),
    'hal_gps': ('platform/esp/arduino_common/src/hal/hal_gps.cpp', ['bool HalGps::syncTime(']),
    # The full scoped branch is extracted under an explicit scheduler boundary;
    # the infinite FreeRTOS task and unrelated GPS/tracking logic are not claimed.
    'gps_schedule': ('platform/esp/arduino_common/src/gps/gps_service.cpp', ['if (!service->gps_time_synced_ || !sys::has_fresh_epoch_observation(sys::epoch_seconds_now()))']),
    'sntp': ('platform/esp/common/include/platform/esp/common/wifi_runtime_impl.h', ['bool is_valid_network_epoch(', 'void stop_sntp_once(', 'void finish_network_time_sync(', 'void network_time_apply_task(']),
    'c6': ('platform/esp/idf_common/src/c6_companion_runtime.cpp', ['void apply_c6_wifi_time_sync(']),
    'rmc': ('platform/esp/idf_common/src/gps_runtime.cpp', ['bool is_valid_epoch(', 'int64_t days_from_civil(', 'bool is_leap_year(', 'uint8_t days_in_month(', 'bool validate_datetime_utc(', 'std::time_t datetime_to_epoch_utc(', 'bool parse_two_digits(', 'bool parse_hhmmss(', 'bool parse_ddmmyy(', 'void maybe_sync_time_from_rmc_locked(']),
}
sources = {name: (root / name).read_bytes() for name, _ in specs.values()}
fragments, generated = [], {}
tokens = re.compile(r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]')
for label, (name, signatures) in specs.items():
    source = sources[name].decode('utf-8').replace('\r\n', '\n')
    parts = []
    for signature in signatures:
        assert source.count(signature) == 1, (name, signature)
        start = source.index(signature)
        brace = source.index('{', start)
        depth = 0
        for token in tokens.finditer(source, brace):
            value = token.group()
            if value == '{':
                depth += 1
            elif value == '}':
                depth -= 1
                if depth == 0:
                    fragment = source[start:token.end()]
                    break
        else:
            raise ValueError(f'Incomplete production method: {name} {signature}')
        parts.append(fragment)
        fragments.append({'source': name, 'signature': signature, 'sha256': hashlib.sha256(fragment.encode()).hexdigest()})
    # Constants remain source-derived as well as the complete method bodies.
    constants = re.findall(r'^constexpr (?:std::time_t|::time_t|uint32_t) (?:kNetworkTimeMinValidEpochSeconds|kMinValidEpochSeconds|kGpsUartPollIntervalMs) = [^;]+;', source, re.MULTILINE)
    text = '\n'.join(constants + parts) + '\n'
    output = f'{label}_platform_actual.inc'
    (build / output).write_text(text, encoding='utf-8')
    generated[output] = hashlib.sha256((build / output).read_bytes()).hexdigest()

names = set(sources)
names.update(p.relative_to(root).as_posix() for p in Path(__file__).parent.glob('*') if p.is_file() and p.suffix in ('.py', '.cpp', '.txt'))
names.update([
    'modules/core_sys/include/sys/epoch_observation.h', 'modules/core_sys/include/sys/epoch_observation_types.h',
    'modules/core_sys/include/sys/epoch_policy.h', 'modules/core_sys/include/sys/clock.h', 'modules/core_sys/include/sys/gnss_epoch.h',
    'modules/core_hostlink/include/hostlink/c6/c6_protocol.h',
    'platform/esp/boards/include/platform/esp/boards/board_runtime.h',
    'boards/t_display_p4/include/boards/t_display_p4/rtc_runtime.h', 'boards/tab5/include/boards/tab5/rtc_runtime.h',
    'platform/esp/idf_common/include/platform/esp/idf_common/tab5_rtc_runtime.h',
    'platform/esp/arduino_common/include/platform/esp/arduino_common/hostlink/hostlink_config_service.h',
    'boards/tlora_pager/include/boards/tlora_pager/tlora_pager_board.h', 'boards/tdeck/include/boards/tdeck/tdeck_board.h',
    'boards/tdeck_pro/include/boards/tdeck_pro/tdeck_pro_board.h',
    'platform/esp/wio_tracker_l2/include/platform/esp/wio_tracker_l2/wio_tracker_l2_board.h',
    'platform/esp/arduino_common/include/platform/esp/arduino_common/gps/gps_service.h',
    'platform/esp/arduino_common/include/hal/hal_gps.h', 'platform/shared/include/board/GpsBoard.h',
])
# Follow the includes actually visible to the host targets, including the
# existing main.cpp companion. Hardware declarations above remain hashed even
# when their environment is supplied by a fixture instead of compiled here.
include_roots = [root / value for value in ('modules/core_sys/include', 'modules/core_chat/include',
                 'modules/core_hostlink/include', 'platform/linux/common/include',
                 'boards/t_display_p4/include', 'boards/tab5/include', 'platform/esp/idf_common/include')]
pending = [Path(__file__).with_name('main.cpp'), Path(__file__).with_name('platform_sources.cpp')]
pending += [build / name for name in generated]
seen = set()
while pending:
    path = pending.pop().resolve()
    if path in seen:
        continue
    seen.add(path)
    if not path.is_relative_to(build):
        names.add(path.relative_to(root).as_posix())
    for include in re.findall(r'^\s*#\s*include\s*[<"]([^">]+)[">]', path.read_text(encoding='utf-8'), re.MULTILINE):
        for directory in (path.parent, *include_roots, build):
            candidate = directory / include
            if candidate.is_file():
                pending.append(candidate)
                break
assert sources == {name: (root / name).read_bytes() for name in sources}, 'Production changed during extraction'
hashes = {name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in sorted(names)}
(build / 'platform_source_dependencies.cmake').write_text('set(PLATFORM_TIME_INPUTS\n' + ''.join(
    f'  "{(root / name).as_posix()}"\n' for name in hashes) + ')\n', encoding='utf-8')
(build / 'platform_source_manifest.json').write_text(json.dumps({
    'source_sha256': hashes, 'extracted_fragments': fragments, 'generated_files_sha256': generated,
    'scope': 'Whole time entry method bodies, actual HalGps forwarder and scoped GPS task resynchronization branch, real GNSS calendar and epoch-observation code. Syscalls/monotonic clock/RTC/TinyGPS/task environment ports; no whole infinite GPS task, host clock, RTC bus, RF, NMEA UART/checksum or physical synchronization claim.'
}, indent=2), encoding='utf-8')
