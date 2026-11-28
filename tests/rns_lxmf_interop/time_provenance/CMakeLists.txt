cmake_minimum_required(VERSION 3.20)
project(time_provenance LANGUAGES CXX)
enable_testing()
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Threads REQUIRED)
add_executable(time_provenance main.cpp)
target_include_directories(time_provenance PRIVATE "${REPO}/modules/core_sys/include" "${REPO}/modules/core_chat/include" "${REPO}/platform/linux/common/include")
target_compile_features(time_provenance PRIVATE cxx_std_17)
target_compile_options(time_provenance PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(time_provenance PRIVATE -fsanitize=address,undefined -Wl,--wrap=adjtimex)
target_link_libraries(time_provenance PRIVATE Threads::Threads)
add_test(NAME time_provenance COMMAND time_provenance)

# Complete real time-source entry methods with explicit OS/RTC/GNSS ports.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate_platform_sources.py"
    "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
include("${CMAKE_CURRENT_BINARY_DIR}/platform_source_dependencies.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PLATFORM_TIME_INPUTS})
add_executable(platform_time_sources platform_sources.cpp)
target_include_directories(platform_time_sources PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
    "${REPO}/modules/core_sys/include" "${REPO}/modules/core_hostlink/include"
    "${REPO}/boards/t_display_p4/include" "${REPO}/boards/tab5/include"
    "${REPO}/platform/esp/idf_common/include")
target_compile_features(platform_time_sources PRIVATE cxx_std_17)
target_compile_options(platform_time_sources PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(platform_time_sources PRIVATE -fsanitize=address,undefined
    -Wl,--wrap=settimeofday -Wl,--wrap=clock_settime -Wl,--wrap=time
    -Wl,--wrap=_ZNSt6chrono3_V212steady_clock3nowEv)
add_test(NAME platform_time_sources COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/verify_platform_sources.py"
    --probe "$<TARGET_FILE:platform_time_sources>"
    --generation-manifest "${CMAKE_CURRENT_BINARY_DIR}/platform_source_manifest.json"
    --output "${CMAKE_BINARY_DIR}/results/platform_time_sources.json")
