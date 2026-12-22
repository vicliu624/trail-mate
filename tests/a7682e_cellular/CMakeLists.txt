cmake_minimum_required(VERSION 3.16)
project(a7682e_cellular LANGUAGES CXX)
enable_testing()
get_filename_component(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    add_compile_options(/utf-8)
endif()

add_executable(cellular_runtime
    test_runtime.cpp
    "${REPO}/modules/ui_mono/src/screens/screen_240x320/cellular_port.cpp"
    "${REPO}/platform/esp/arduino_common/src/a7682e_cellular_screen_port.cpp"
    "${REPO}/platform/esp/arduino_common/src/a7682e_cellular_runtime.cpp")
target_compile_definitions(cellular_runtime PRIVATE
    ARDUINO_T_DECK_PRO=1 TRAIL_MATE_TDECK_PRO_A7682E=1)
target_include_directories(cellular_runtime PRIVATE
    stubs
    "${REPO}/boards/tdeck_pro/include"
    "${REPO}/platform/esp/arduino_common/src"
    "${REPO}/platform/esp/boards/include"
    "${REPO}/modules/ui_mono/include"
    "${REPO}/modules/core_sys/include")

foreach(scenario registration outgoing incoming auto_answer clcc recents submit timeout prompt interleaved
                 direct storage inbox invalid shutdown modem_loss cellular_off
                 airplane_default airplane_on airplane_off airplane_request airplane_submit
                 auto_clock manual_clock network_time fresh_clock clock_write_failure
                 mute blocked_numbers blocked_auto blocked_waiting
                 voicemail_unsupported voicemail_delay voicemail_upload voicemail_greeting_failure
                 voicemail_upload_rejected voicemail_mute_failure voicemail_saved
                 voicemail_manual voicemail_reject voicemail_blocked voicemail_short voicemail_remote
                 voicemail_limit voicemail_error recording_library saved_calls
                 data_activation data_opt_out data_recovery data_unregistered)
    add_test(NAME a7682e_${scenario} COMMAND cellular_runtime ${scenario})
endforeach()

add_executable(sms_pdu test_sms_pdu.cpp)
target_include_directories(sms_pdu PRIVATE "${REPO}/platform/esp/arduino_common/src")
add_test(NAME a7682e_sms_pdu COMMAND sms_pdu)

add_executable(network_clock test_network_clock.cpp)
target_include_directories(network_clock PRIVATE
    "${REPO}/platform/esp/arduino_common/src"
    "${REPO}/modules/core_sys/include")
add_test(NAME a7682e_network_clock COMMAND network_clock)

# The sibling board must not acquire a dependency on persisted airplane settings.
add_executable(airplane_pcm512a test_pcm512a.cpp)
target_include_directories(airplane_pcm512a PRIVATE "${REPO}/modules/core_sys/include")
target_compile_definitions(airplane_pcm512a PRIVATE ARDUINO_T_DECK_PRO=1 TRAIL_MATE_TDECK_PRO_PCM512A=1)
add_test(NAME airplane_pcm512a COMMAND airplane_pcm512a)
