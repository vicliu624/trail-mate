cmake_minimum_required(VERSION 3.20)
project(linux_incoming_durability LANGUAGES CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# The parent owns the one full-runtime build. This target never creates a
# second common runtime or imports an unverified historical desktop archive.
if(NOT TARGET linux_ratchet_runtime)
    message(FATAL_ERROR "Add this directory after the existing linux_ratchet_runtime target")
endif()
get_filename_component(INCOMING_TEST_REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
get_target_property(INCOMING_RUNTIME_INCLUDES linux_ratchet_runtime INTERFACE_INCLUDE_DIRECTORIES)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py"
    "${INCOMING_TEST_REPO}" "${CMAKE_CURRENT_BINARY_DIR}" ${INCOMING_RUNTIME_INCLUDES}
    COMMAND_ERROR_IS_FATAL ANY)
include("${CMAKE_CURRENT_BINARY_DIR}/source_dependencies.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${LINUX_INCOMING_TEST_INPUTS})
add_executable(linux_incoming_durability main.cpp)
target_compile_features(linux_incoming_durability PRIVATE cxx_std_20)
target_compile_options(linux_incoming_durability PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie)
target_link_options(linux_incoming_durability PRIVATE -fsanitize=address,undefined -no-pie
    "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/linux_incoming_durability.map")
target_link_libraries(linux_incoming_durability PRIVATE linux_ratchet_runtime)

# Explicit opt-in: ordinary configuration must not run a caller-specific ABI
# probe or imply this as-yet-unexecuted worker acceptance has passed.
option(TRAIL_MATE_INCOMING_WORKER_TESTS "Build actual incoming worker acceptance" OFF)
if(TRAIL_MATE_INCOMING_WORKER_TESTS)
    set(INCOMING_SYMBOL_INCLUDES)
    foreach(path IN LISTS INCOMING_RUNTIME_INCLUDES)
        list(APPEND INCOMING_SYMBOL_INCLUDES "-I${path}")
    endforeach()
    execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -std=c++20 ${INCOMING_SYMBOL_INCLUDES}
        -c "${CMAKE_CURRENT_LIST_DIR}/worker_commit_symbol.cpp" -o "${CMAKE_CURRENT_BINARY_DIR}/worker_commit_symbol.o"
        COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND "${CMAKE_NM}" --undefined-only "${CMAKE_CURRENT_BINARY_DIR}/worker_commit_symbol.o"
        OUTPUT_VARIABLE INCOMING_SYMBOLS COMMAND_ERROR_IS_FATAL ANY)
    string(REGEX MATCH "[^ \r\n]+commitIncoming[^ \r\n]+" INCOMING_COMMIT_SYMBOL "${INCOMING_SYMBOLS}")
    string(REGEX MATCH "[^ \r\n]+LinuxReticulumNetwork[^ \r\n]+tick[^ \r\n]+" INCOMING_NETWORK_TICK_SYMBOL "${INCOMING_SYMBOLS}")
    if(NOT INCOMING_COMMIT_SYMBOL OR NOT INCOMING_NETWORK_TICK_SYMBOL)
        message(FATAL_ERROR "Incoming worker production ABI symbols not found")
    endif()
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/worker_commit_symbol.h"
        "#define INCOMING_COMMIT_SYMBOL \"${INCOMING_COMMIT_SYMBOL}\"\n#define INCOMING_NETWORK_TICK_SYMBOL \"${INCOMING_NETWORK_TICK_SYMBOL}\"\n")
    add_executable(linux_incoming_worker worker_main.cpp worker_wrap.cpp)
    target_compile_features(linux_incoming_worker PRIVATE cxx_std_20)
    target_include_directories(linux_incoming_worker PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_options(linux_incoming_worker PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie)
    target_link_options(linux_incoming_worker PRIVATE -fsanitize=address,undefined -no-pie
        "-Wl,--wrap=${INCOMING_COMMIT_SYMBOL}" "-Wl,--wrap=${INCOMING_NETWORK_TICK_SYMBOL}"
        "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/linux_incoming_worker.map")
    target_link_libraries(linux_incoming_worker PRIVATE linux_ratchet_runtime)
endif()
