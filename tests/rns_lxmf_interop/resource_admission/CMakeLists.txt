cmake_minimum_required(VERSION 3.20)
project(resource_admission LANGUAGES C CXX)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(OpenSSL REQUIRED)
find_package(BZip2 REQUIRED)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
set(CHAT "${REPO}/modules/core_chat/src")
set(ED "${CHAT}/infra/meshcore/crypto/ed25519")
add_executable(resource_admission main.cpp
    "${CHAT}/infra/lxmf/lxmf_wire.cpp"
    "${CHAT}/infra/lxmf/lxmf_link_manager.cpp"
    "${CHAT}/infra/lxmf/lxmf_link_runtime.cpp"
    "${CHAT}/infra/lxmf/lxmf_resource_runtime.cpp"
    "${CHAT}/infra/reticulum/reticulum_wire.cpp"
    "${ED}/keypair.c" "${ED}/sign.c" "${ED}/verify.c" "${ED}/sha512.c" "${ED}/ge.c" "${ED}/fe.c" "${ED}/sc.c")
target_include_directories(resource_admission PRIVATE "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_CURRENT_BINARY_DIR}" "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include")
target_compile_definitions(resource_admission PRIVATE ESP_PLATFORM TRAIL_MATE_HAS_OPENSSL=1)
set_source_files_properties("${CHAT}/infra/reticulum/reticulum_wire.cpp" PROPERTIES COMPILE_OPTIONS "-UESP_PLATFORM")
target_compile_features(resource_admission PRIVATE cxx_std_17)
target_compile_options(resource_admission PRIVATE -UNDEBUG -fno-omit-frame-pointer "$<$<COMPILE_LANGUAGE:CXX>:-fsanitize=address,undefined;-fno-exceptions>" "$<$<COMPILE_LANGUAGE:C>:-fsanitize=address,undefined>")
target_link_options(resource_admission PRIVATE -fsanitize=address,undefined)
target_link_libraries(resource_admission PRIVATE OpenSSL::Crypto BZip2::BZip2)
