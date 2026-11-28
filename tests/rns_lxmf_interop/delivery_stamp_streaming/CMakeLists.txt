cmake_minimum_required(VERSION 3.20)
project(delivery_stamp_streaming_prototype LANGUAGES CXX)
find_package(OpenSSL REQUIRED)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(INPUTS "${CMAKE_CURRENT_LIST_FILE}" "${CMAKE_CURRENT_LIST_DIR}/delivery_stamp_job.h"
    "${CMAKE_CURRENT_LIST_DIR}/probe.cpp" "${CMAKE_CURRENT_LIST_DIR}/reference.py"
    "${CMAKE_CURRENT_LIST_DIR}/manifest.py" "${CMAKE_CURRENT_LIST_DIR}/README.md"
    "${CMAKE_CURRENT_LIST_DIR}/../requirements-reference.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${INPUTS})
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/manifest.py"
    "${CMAKE_CURRENT_BINARY_DIR}/generation_manifest.json" ${INPUTS}
    COMMAND_ERROR_IS_FATAL ANY)
add_executable(delivery_stamp_streaming probe.cpp)
target_compile_features(delivery_stamp_streaming PRIVATE cxx_std_17)
target_compile_options(delivery_stamp_streaming PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie -fstack-usage)
target_link_options(delivery_stamp_streaming PRIVATE -fsanitize=address,undefined -no-pie)
target_link_libraries(delivery_stamp_streaming PRIVATE OpenSSL::Crypto)
