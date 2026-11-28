cmake_minimum_required(VERSION 3.20)
project(network_stamp_audit LANGUAGES CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(OpenSSL REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
add_executable(network_stamp_audit main.cpp
    "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/announce_verifier.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/path_request_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/link_handshake_wire.cpp")
target_include_directories(network_stamp_audit PRIVATE "${REPO}/modules/core_chat/include")
target_compile_definitions(network_stamp_audit PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_compile_features(network_stamp_audit PRIVATE cxx_std_17)
target_compile_options(network_stamp_audit PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(network_stamp_audit PRIVATE -fsanitize=address,undefined)
target_link_libraries(network_stamp_audit PRIVATE OpenSSL::Crypto)

add_executable(network_stamp_jobs jobs.cpp
    "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/link_handshake_wire.cpp")
target_include_directories(network_stamp_jobs PRIVATE "${REPO}/modules/core_chat/include")
target_compile_definitions(network_stamp_jobs PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_compile_features(network_stamp_jobs PRIVATE cxx_std_17)
target_compile_options(network_stamp_jobs PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(network_stamp_jobs PRIVATE -fsanitize=address,undefined)
target_link_libraries(network_stamp_jobs PRIVATE OpenSSL::Crypto)

add_executable(network_stamp_state state.cpp)
target_include_directories(network_stamp_state PRIVATE "${REPO}/modules/core_chat/include")
target_compile_features(network_stamp_state PRIVATE cxx_std_17)
target_compile_options(network_stamp_state PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(network_stamp_state PRIVATE -fsanitize=address,undefined)
