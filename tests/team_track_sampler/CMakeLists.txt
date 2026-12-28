cmake_minimum_required(VERSION 3.16)
project(team_track_sampler LANGUAGES CXX)
enable_testing()
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(MODULES "${ROOT}/modules")
set(TEAM "${MODULES}/core_team")
add_executable(team_track_sampler
    test_team_track_sampler.cpp
    "${TEAM}/src/usecase/team_controller.cpp"
    "${TEAM}/src/usecase/team_service.cpp"
    "${TEAM}/src/usecase/team_track_sampler.cpp"
    "${TEAM}/src/protocol/team_track.cpp"
    "${TEAM}/src/protocol/team_position.cpp"
    "${TEAM}/src/protocol/team_waypoint.cpp"
    "${TEAM}/src/protocol/team_mgmt.cpp"
    "${TEAM}/src/protocol/team_chat.cpp"
    "${TEAM}/src/protocol/team_wire.cpp"
    "${MODULES}/core_hostlink/src/hostlink_service_codec.cpp"
    "${MODULES}/core_hostlink/src/hostlink_codec.cpp")
target_compile_features(team_track_sampler PRIVATE cxx_std_17)
target_include_directories(team_track_sampler PRIVATE
    "${TEAM}/include" "${MODULES}/core_chat/include" "${MODULES}/core_sys/include"
    "${MODULES}/core_gps/include" "${MODULES}/core_hostlink/include"
    "${ROOT}/platform/esp/arduino_common/include")
target_compile_definitions(team_track_sampler PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
target_compile_options(team_track_sampler PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/UNDEBUG,-UNDEBUG>)
add_test(NAME team_track_sampler COMMAND team_track_sampler)
