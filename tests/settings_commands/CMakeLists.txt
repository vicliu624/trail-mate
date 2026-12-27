cmake_minimum_required(VERSION 3.20)
project(trailmate_settings_commands LANGUAGES CXX)
include(CTest)
option(TRAILMATE_TEST_ADDRESS_SANITIZER "Enable ASan where the host virtual address space supports it" ON)
set(TEST_SANITIZERS undefined)
if(TRAILMATE_TEST_ADDRESS_SANITIZER)
    set(TEST_SANITIZERS "address,undefined")
endif()
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
add_executable(settings_position
    test_position.cpp
    "${ROOT}/modules/ui_shared/src/ui/screens/settings/settings_channel_actions.cpp"
    "${ROOT}/modules/ui_shared/src/ui/presentation_sources/runtime_boolean_settings.cpp"
    "${ROOT}/modules/ui_shared/src/ui/presentation_sources/runtime_radio_settings.cpp"
    "${ROOT}/modules/ui_shared/src/ui/presentation_sources/runtime_profile_settings.cpp"
    "${ROOT}/modules/ui_shared/src/ui/presentation_sources/runtime_settings_source.cpp"
    "${ROOT}/modules/core_chat/src/infra/meshtastic/mt_region.cpp"
    "${ROOT}/modules/core_chat/src/infra/meshtastic/mt_radio_config.cpp"
    "${ROOT}/modules/core_chat/src/infra/meshcore/mc_region_presets.cpp"
    "${ROOT}/modules/core_chat/src/infra/mesh_protocol_utils.cpp"
    "${ROOT}/modules/core_sys/src/sys/clock.cpp"
    "${ROOT}/modules/ui_shared/src/ui/presentation_sources/runtime_position_settings.cpp")
foreach(module core_sys core_chat core_gps ui_shared ui_presentation)
    target_include_directories(settings_position PRIVATE "${ROOT}/modules/${module}/include")
endforeach()
target_include_directories(settings_position PRIVATE "${ROOT}/modules/core_chat/generated" "${ROOT}/modules/core_chat/third_party/nanopb")
target_compile_features(settings_position PRIVATE cxx_std_17)
target_compile_definitions(settings_position PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_compile_definitions(settings_position PRIVATE TRAIL_MATE_PLATFORM_LINUX=1)
endif()
target_compile_options(settings_position PRIVATE -UNDEBUG -Wall -Wextra -Werror -ffunction-sections -fdata-sections -fsanitize=${TEST_SANITIZERS} -fno-omit-frame-pointer -fno-pie)
target_link_options(settings_position PRIVATE -Wl,--gc-sections -fsanitize=${TEST_SANITIZERS} -no-pie)
add_test(NAME settings_position COMMAND settings_position)
add_executable(settings_wifi test_wifi.cpp)
target_include_directories(settings_wifi PRIVATE "${ROOT}/modules/ui_shared/include" "${ROOT}/modules/core_sys/include")
target_compile_features(settings_wifi PRIVATE cxx_std_17)
target_compile_options(settings_wifi PRIVATE -UNDEBUG -Wall -Wextra -Werror -fsanitize=${TEST_SANITIZERS} -fno-pie)
target_link_options(settings_wifi PRIVATE -fsanitize=${TEST_SANITIZERS} -no-pie)
add_test(NAME settings_wifi COMMAND settings_wifi)
