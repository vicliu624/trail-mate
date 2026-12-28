cmake_minimum_required(VERSION 3.16)
project(position_actions LANGUAGES C CXX)
enable_testing()
get_filename_component(MODULES "${CMAKE_CURRENT_LIST_DIR}/../../modules" ABSOLUTE)
set(CHAT "${MODULES}/core_chat")
set(NANOPB "${CHAT}/third_party/nanopb")
add_executable(position_actions
    test_position_actions.cpp
    "${CHAT}/src/infra/meshtastic/mt_protocol_helpers.cpp"
    "${CHAT}/src/runtime/meshtastic_position_core.cpp"
    "${CHAT}/src/runtime/meshtastic_waypoint_core.cpp"
    "${NANOPB}/pb_common.c"
    "${NANOPB}/pb_encode.c"
    "${NANOPB}/pb_decode.c")
foreach(message IN ITEMS mesh telemetry config module_config channel xmodem device_ui remote_hardware)
    target_sources(position_actions PRIVATE "${CHAT}/generated/meshtastic/${message}.pb.cpp")
endforeach()
target_compile_features(position_actions PRIVATE cxx_std_17)
target_compile_definitions(position_actions PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
target_include_directories(position_actions PRIVATE
    "${CHAT}/include" "${CHAT}/generated" "${NANOPB}"
    "${MODULES}/core_sys/include" "${MODULES}/core_gps/include")
if(MSVC)
    target_compile_options(position_actions PRIVATE /UNDEBUG /Gy)
    target_link_options(position_actions PRIVATE /OPT:REF)
else()
    target_compile_options(position_actions PRIVATE -UNDEBUG -ffunction-sections -fdata-sections)
    if(APPLE)
        target_link_options(position_actions PRIVATE -Wl,-dead_strip)
    else()
        target_link_options(position_actions PRIVATE -Wl,--gc-sections)
    endif()
endif()
add_test(NAME position_actions COMMAND position_actions)
