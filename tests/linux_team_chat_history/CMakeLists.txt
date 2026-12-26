cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(trailmate_team_history_tests LANGUAGES CXX)
    include(CTest)
endif()
get_filename_component(TEAM_HISTORY_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
find_package(SQLite3 REQUIRED)
find_package(Threads REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(team_controller_source "${TEAM_HISTORY_ROOT}/modules/ui_shared/src/ui/screens/chat/chat_ui_controller.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${team_controller_source}")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/extract_team_ui.py"
    "${team_controller_source}" "${CMAKE_CURRENT_BINARY_DIR}/team_ui_branches.inc"
    RESULT_VARIABLE team_branch_extraction)
if(NOT team_branch_extraction EQUAL 0)
    message(FATAL_ERROR "Unable to freeze exact Team controller branches")
endif()
option(TEAM_HISTORY_SANITIZERS "Instrument the standalone Team history tests" OFF)

add_library(trailmate_team_history_test_core STATIC
    "${TEAM_HISTORY_ROOT}/platform/linux/common/src/platform/linux/team_chat_log_store.cpp"
    "${TEAM_HISTORY_ROOT}/platform/linux/common/src/platform/linux/team_snapshot_store.cpp"
    "${TEAM_HISTORY_ROOT}/platform/linux/common/src/platform/linux/runtime_paths.cpp"
    "${TEAM_HISTORY_ROOT}/platform/linux/common/src/platform/ui/team_ui_store_runtime.cpp"
    "${TEAM_HISTORY_ROOT}/modules/ui_shared/src/ui/team_persistence/team_ui_snapshot_codec.cpp"
    "${TEAM_HISTORY_ROOT}/modules/ui_shared/src/ui/presentation_sources/team_chat_presentation_source.cpp"
    "${TEAM_HISTORY_ROOT}/modules/ui_shared/src/ui/team_presentation/team_rich_payload_projector.cpp"
    "${TEAM_HISTORY_ROOT}/modules/ui_shared/src/ui/presentation_sources/team_chat_action_sink.cpp"
    "${TEAM_HISTORY_ROOT}/modules/ui_shared/src/ui/team_actions/team_chat_command_runtime.cpp"
    "${TEAM_HISTORY_ROOT}/modules/ui_shared/src/ui/team_actions/team_action_runtime_sink.cpp"
    "${TEAM_HISTORY_ROOT}/modules/ui_shared/src/ui/screens/team/team_page_activity_sink.cpp"
    "${TEAM_HISTORY_ROOT}/modules/ui_shared/src/ui/screens/team/team_page_activity_adapters.cpp"
    "${TEAM_HISTORY_ROOT}/modules/ui_shared/src/ui/screens/chat/chat_team_workflow.cpp"
    "${TEAM_HISTORY_ROOT}/modules/ui_presentation/src/chat/chat_workspace_model.cpp"
    "${TEAM_HISTORY_ROOT}/modules/core_team/src/protocol/team_chat.cpp"
    "${TEAM_HISTORY_ROOT}/modules/core_team/src/protocol/team_position.cpp"
    "${TEAM_HISTORY_ROOT}/modules/core_team/src/protocol/team_track.cpp"
    "${TEAM_HISTORY_ROOT}/modules/core_team/src/protocol/team_location_marker.cpp"
    "${TEAM_HISTORY_ROOT}/modules/core_sys/src/sys/clock.cpp"
    "${TEAM_HISTORY_ROOT}/modules/ui_shared/tests/support/ui_feedback_capture.cpp")
target_include_directories(trailmate_team_history_test_core PUBLIC
    "${TEAM_HISTORY_ROOT}/platform/linux/common/include"
    "${TEAM_HISTORY_ROOT}/modules/core_sys/include"
    "${TEAM_HISTORY_ROOT}/modules/core_team/include"
    "${TEAM_HISTORY_ROOT}/modules/core_gps/include"
    "${TEAM_HISTORY_ROOT}/modules/core_chat/include"
    "${TEAM_HISTORY_ROOT}/modules/ui_shared/include"
    "${TEAM_HISTORY_ROOT}/modules/ui_presentation/include"
    "${TEAM_HISTORY_ROOT}/modules/ui_shared/tests/support")
target_include_directories(trailmate_team_history_test_core PRIVATE
    "${TEAM_HISTORY_ROOT}/modules/ui_shared/tests/stubs")
target_compile_features(trailmate_team_history_test_core PUBLIC cxx_std_17)
target_link_libraries(trailmate_team_history_test_core PUBLIC SQLite::SQLite3)
target_compile_options(trailmate_team_history_test_core PUBLIC -UNDEBUG)
if(TEAM_HISTORY_SANITIZERS)
    target_compile_options(trailmate_team_history_test_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie)
    target_link_options(trailmate_team_history_test_core PUBLIC -fsanitize=address,undefined -no-pie)
endif()
add_executable(trailmate_team_history test_team_history.cpp)
target_include_directories(trailmate_team_history PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(trailmate_team_history PRIVATE trailmate_team_history_test_core)
add_test(NAME trailmate_team_history_failures COMMAND trailmate_team_history suite)
add_test(NAME trailmate_team_history_cold_process
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/cold_process.py" "$<TARGET_FILE:trailmate_team_history>")
foreach(smoke IN ITEMS team_chat_action_sink team_chat_command_runtime team_action_runtime_sink team_chat_presentation_source team_page_activity_sink chat_team_workflow)
    add_executable(team_history_${smoke} "${TEAM_HISTORY_ROOT}/modules/ui_shared/tests/test_${smoke}.cpp")
    target_link_libraries(team_history_${smoke} PRIVATE trailmate_team_history_test_core)
    if(smoke STREQUAL "team_chat_command_runtime")
        target_link_libraries(team_history_${smoke} PRIVATE Threads::Threads)
    endif()
    add_test(NAME team_history_${smoke} COMMAND team_history_${smoke})
endforeach()
