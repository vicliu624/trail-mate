cmake_minimum_required(VERSION 3.20)
project(call_runtime_preparation LANGUAGES CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Threads REQUIRED)
enable_testing()
add_executable(call_runtime_preparation main.cpp "${REPO}/modules/core_sys/src/sys/clock.cpp")
target_compile_definitions(call_runtime_preparation PRIVATE
    CALL_RUNTIME_IMPLEMENTATION="${REPO}/modules/core_sys/src/platform/ui/reticulum_call_runtime.cpp")
add_executable(call_runtime_legacy "${REPO}/modules/core_sys/tests/test_reticulum_call_runtime.cpp"
    "${REPO}/modules/core_sys/src/platform/ui/reticulum_call_runtime.cpp" "${REPO}/modules/core_sys/src/sys/clock.cpp")
set(TARGETS call_runtime_preparation call_runtime_legacy)
if(CALL_RUNTIME_BASELINE_ROOT)
    add_executable(call_runtime_baseline footprint.cpp ports.cpp "${REPO}/modules/core_sys/src/sys/clock.cpp")
    target_compile_definitions(call_runtime_baseline PRIVATE
        CALL_RUNTIME_IMPLEMENTATION="${CALL_RUNTIME_BASELINE_ROOT}/reticulum_call_runtime.cpp")
    target_include_directories(call_runtime_baseline BEFORE PRIVATE "${CALL_RUNTIME_BASELINE_ROOT}/include")
    list(APPEND TARGETS call_runtime_baseline)
endif()
foreach(target IN LISTS TARGETS)
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_include_directories(${target} PRIVATE "${REPO}/modules/core_sys/include")
    target_compile_options(${target} PRIVATE -UNDEBUG -Wall -Wextra -Werror -fsanitize=address,undefined
        -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie -fstack-usage)
    target_link_options(${target} PRIVATE -fsanitize=address,undefined -no-pie
        "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/${target}.map")
    target_link_libraries(${target} PRIVATE Threads::Threads)
    add_test(NAME ${target} COMMAND ${target})
    set_tests_properties(${target} PROPERTIES TIMEOUT 20 ENVIRONMENT
        "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
endforeach()
