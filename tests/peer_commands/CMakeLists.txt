cmake_minimum_required(VERSION 3.16)
project(trailmate_peer_commands LANGUAGES CXX)
enable_testing()
get_filename_component(MODULES "${CMAKE_CURRENT_LIST_DIR}/../../modules" ABSOLUTE)
add_executable(peer_commands
    test_peer_commands.cpp
    "${MODULES}/core_chat/src/infra/mesh_protocol_utils.cpp"
    "${MODULES}/core_chat/src/infra/mesh_peer_directory_core.cpp"
    "${MODULES}/core_chat/src/usecase/contact_service.cpp"
    "${MODULES}/core_sys/src/sys/clock.cpp")
target_compile_definitions(peer_commands PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
target_compile_features(peer_commands PRIVATE cxx_std_17)
target_include_directories(peer_commands PRIVATE
    "${MODULES}/core_chat/include" "${MODULES}/core_gps/include"
    "${MODULES}/core_sys/include" "${MODULES}/core_team/include"
    "${MODULES}/ui_presentation/include" "${MODULES}/ui_shared/include"
    "${MODULES}/ui_shared/tests/stubs")
if(MSVC)
    target_compile_options(peer_commands PRIVATE /UNDEBUG)
else()
    target_compile_options(peer_commands PRIVATE -UNDEBUG)
endif()
add_test(NAME peer_commands COMMAND peer_commands)
