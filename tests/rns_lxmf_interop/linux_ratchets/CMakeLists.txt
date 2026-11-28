cmake_minimum_required(VERSION 3.20)
project(rns_linux_ratchets LANGUAGES C CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
get_filename_component(TRAIL_MATE_REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Threads REQUIRED)
include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateLinuxSources.cmake")
if(NOT TARGET linux_ratchet_runtime)
    trailmate_add_linux_common(linux_ratchet_runtime)
    target_compile_options(linux_ratchet_runtime PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie)
endif()

# Ask this compiler for the exact C++ ABI symbol, instead of hard-coding GCC's
# mangling. Observe both the legacy text entry and the worker's prepared-envelope
# entry, forwarding every argument unchanged to their production implementations.
set(SYMBOL_INCLUDES)
foreach(path IN LISTS TRAIL_MATE_LINUX_COMMON_INCLUDES)
    list(APPEND SYMBOL_INCLUDES "-I${path}")
endforeach()
execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -std=c++20 ${SYMBOL_INCLUDES}
    -c "${CMAKE_CURRENT_LIST_DIR}/encoder_symbol.cpp" -o "${CMAKE_CURRENT_BINARY_DIR}/encoder_symbol.o"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_NM}" --undefined-only "${CMAKE_CURRENT_BINARY_DIR}/encoder_symbol.o"
    OUTPUT_VARIABLE SYMBOLS COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCH "[^ \r\n]+encodePropagatedText[^ \r\n]+" ENCODER_SYMBOL "${SYMBOLS}")
string(REGEX MATCH "[^ \r\n]+encodePropagatedEnvelope[^ \r\n]+" PREPARED_ENCODER_SYMBOL "${SYMBOLS}")
if(NOT ENCODER_SYMBOL OR NOT PREPARED_ENCODER_SYMBOL)
    message(FATAL_ERROR "Production legacy/prepared encoder ABI symbols not found")
endif()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/encoder_symbol.h"
    "#define ENCODER_SYMBOL \"${ENCODER_SYMBOL}\"\n#define PREPARED_ENCODER_SYMBOL \"${PREPARED_ENCODER_SYMBOL}\"\n")
add_executable(linux_ratchets linux_ratchets.cpp)
target_include_directories(linux_ratchets PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(linux_ratchets PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie)
target_link_options(linux_ratchets PRIVATE -fsanitize=address,undefined -no-pie "-Wl,--wrap=${ENCODER_SYMBOL}"
    "-Wl,--wrap=${PREPARED_ENCODER_SYMBOL}"
    "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/linux_ratchets.map")
target_link_libraries(linux_ratchets PRIVATE linux_ratchet_runtime)
foreach(control IN ITEMS legacy upload)
    if(control STREQUAL "legacy")
        set(CONTROL_SOURCE "${CMAKE_CURRENT_LIST_DIR}/../linux/linux_ingress_acceptance.cpp")
    else()
        set(CONTROL_SOURCE "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_reticulum_upload_test.cpp")
    endif()
    add_executable(linux_ratchets_${control} "${CONTROL_SOURCE}")
    target_compile_options(linux_ratchets_${control} PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie)
    target_link_options(linux_ratchets_${control} PRIVATE -fsanitize=address,undefined -no-pie)
    target_link_libraries(linux_ratchets_${control} PRIVATE linux_ratchet_runtime)
endforeach()
add_custom_target(linux_ratchets_acceptance DEPENDS linux_ratchets linux_ratchets_legacy linux_ratchets_upload)
