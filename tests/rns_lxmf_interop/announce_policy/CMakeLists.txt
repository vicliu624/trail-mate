cmake_minimum_required(VERSION 3.20)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(OpenSSL REQUIRED)
set(ESP "${REPO}/platform/esp/arduino_common")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${CMAKE_CURRENT_LIST_DIR}/main.inc"
    "${REPO}/tests/rns_lxmf_interop/announce/announce_probe.cpp"
    "${ESP}/src/platform_ui_wifi_access_runtime.cpp" "${ESP}/src/chat/infra/reticulum/reticulum_interfaces.cpp")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}"
    COMMAND_ERROR_IS_FATAL ANY)
add_executable(announce_policy "${CMAKE_CURRENT_BINARY_DIR}/announce_policy.cpp"
    "${REPO}/modules/core_chat/src/infra/rnode/rnode_packet_wire.cpp"
    "${ESP}/src/chat/infra/lxmf/lxmf_announce_scheduler.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_wire.cpp")
target_compile_features(announce_policy PRIVATE cxx_std_17)
target_compile_definitions(announce_policy PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(announce_policy PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/../announce"
    "${REPO}/tests/rns_lxmf_interop/announce" "${ESP}/include"
    "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include")
target_compile_options(announce_policy PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(announce_policy PRIVATE -fsanitize=address,undefined)
target_link_libraries(announce_policy PRIVATE OpenSSL::Crypto)
