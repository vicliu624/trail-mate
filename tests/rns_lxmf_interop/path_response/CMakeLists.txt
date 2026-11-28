cmake_minimum_required(VERSION 3.20)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(OpenSSL REQUIRED)
set(ESP "${REPO}/platform/esp/arduino_common")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${ESP}/src/chat/infra/lxmf/lxmf_adapter.cpp"
    "${ESP}/src/chat/infra/reticulum/reticulum_interfaces.cpp"
    "${REPO}/modules/core_chat/include/chat/infra/lxmf/lxmf_path_response_budget.h"
    "${REPO}/tests/rns_lxmf_interop/announce/announce_probe.cpp")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}"
    COMMAND_ERROR_IS_FATAL ANY)
add_executable(path_response "${CMAKE_CURRENT_BINARY_DIR}/path_response.cpp"
    "${ESP}/src/chat/infra/lxmf/lxmf_announce_scheduler.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/path_request_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_path_manager.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_transport_runtime.cpp"
    "${REPO}/modules/core_chat/src/infra/rnode/rnode_packet_wire.cpp")
target_compile_features(path_response PRIVATE cxx_std_17)
target_compile_definitions(path_response PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(path_response PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/../announce"
    "${REPO}/tests/rns_lxmf_interop/announce"
    "${ESP}/include" "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include")
target_compile_options(path_response PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(path_response PRIVATE -fsanitize=address,undefined)
target_link_libraries(path_response PRIVATE OpenSSL::Crypto)
add_executable(path_response_budget budget_test.cpp
    "${REPO}/modules/core_chat/src/infra/rnode/rnode_packet_wire.cpp")
target_compile_features(path_response_budget PRIVATE cxx_std_17)
target_include_directories(path_response_budget PRIVATE "${REPO}/modules/core_chat/include")
target_compile_options(path_response_budget PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(path_response_budget PRIVATE -fsanitize=address,undefined)
add_test(NAME path_response_budget COMMAND path_response_budget)
add_executable(path_response_airtime_grid airtime_grid.cpp
    "${REPO}/modules/core_chat/src/infra/rnode/rnode_packet_wire.cpp")
target_compile_features(path_response_airtime_grid PRIVATE cxx_std_17)
target_include_directories(path_response_airtime_grid PRIVATE "${REPO}/modules/core_chat/include")
target_compile_options(path_response_airtime_grid PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(path_response_airtime_grid PRIVATE -fsanitize=address,undefined)
add_test(NAME path_response_airtime_grid COMMAND path_response_airtime_grid)
