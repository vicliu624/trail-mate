cmake_minimum_required(VERSION 3.20)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(ESP "${REPO}/platform/esp/arduino_common")
set(CHAT "${REPO}/modules/core_chat/src")
set(LINUX "${REPO}/platform/linux/common")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(OpenSSL REQUIRED)
find_package(SQLite3 REQUIRED)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${CMAKE_CURRENT_LIST_DIR}/main.inc"
    "${REPO}/tests/rns_lxmf_interop/reference_announce_clock.py"
    "${REPO}/tests/rns_lxmf_interop/announce/announce_probe.cpp"
    "${ESP}/src/chat/infra/lxmf/lxmf_adapter.cpp")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py"
    "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
include("${CMAKE_CURRENT_BINARY_DIR}/source_dependencies.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CLOCK_PROBE_INPUTS})
file(GLOB ED "${CHAT}/infra/meshcore/crypto/ed25519/*.c")
add_executable(announce_clock "${CMAKE_CURRENT_BINARY_DIR}/announce_clock.cpp"
    "${CHAT}/infra/rnode/rnode_packet_wire.cpp"
    "${ESP}/src/chat/infra/lxmf/lxmf_announce_scheduler.cpp"
    "${CHAT}/infra/reticulum/reticulum_wire.cpp" "${CHAT}/infra/lxmf/lxmf_wire.cpp"
    "${LINUX}/src/chat/linux_reticulum_announce.cpp"
    "${LINUX}/src/mesh/linux_reticulum_identity.cpp"
    "${LINUX}/src/platform/linux/identity_owner_lease.cpp"
    "${LINUX}/src/platform/linux/runtime_paths.cpp"
    "${LINUX}/src/platform/ui/settings_store.cpp" ${ED})
target_compile_features(announce_clock PRIVATE cxx_std_17)
target_compile_definitions(announce_clock PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(announce_clock PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/../announce"
    "${ESP}/include" "${REPO}/modules/core_chat/include"
    "${REPO}/modules/core_sys/include" "${LINUX}/include")
target_compile_options(announce_clock PRIVATE -UNDEBUG -fno-omit-frame-pointer
    -fsanitize=address,undefined)
target_link_options(announce_clock PRIVATE -fsanitize=address,undefined)
target_link_libraries(announce_clock PRIVATE OpenSSL::Crypto SQLite::SQLite3)
