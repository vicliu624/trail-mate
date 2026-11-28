cmake_minimum_required(VERSION 3.20)
project(propagation_custody_store LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(OpenSSL REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_executable(custody_store probe.cpp sd_runtime.cpp sqlite_fault_vfs.cpp
    "${ROOT}/platform/esp/common/src/storage/propagation_custody_file_store.cpp"
    "${ROOT}/platform/esp/arduino_common/src/storage/sd_record_file_io.cpp"
    "${ROOT}/platform/linux/common/src/chat/linux_sqlite_propagation_custody_store.cpp")
target_include_directories(custody_store PRIVATE stubs
    "${ROOT}/modules/core_chat/include" "${ROOT}/modules/core_hostlink/include" "${ROOT}/modules/core_geocaching/include"
    "${ROOT}/platform/esp/common/include" "${ROOT}/platform/esp/arduino_common/include"
    "${ROOT}/platform/linux/common/include")
target_link_libraries(custody_store PRIVATE OpenSSL::Crypto SQLite::SQLite3)
target_compile_options(custody_store PRIVATE -UNDEBUG -Wall -Wextra -Werror -Wno-deprecated-declarations -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -fstack-usage)
target_link_options(custody_store PRIVATE -fsanitize=address,undefined -no-pie "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/custody_store.map")
enable_testing()
add_test(NAME custody_providers COMMAND custody_store component "${CMAKE_CURRENT_BINARY_DIR}/component-data")
add_test(NAME custody_cold_process COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/cold_process.py"
    --probe "$<TARGET_FILE:custody_store>" --scratch "${CMAKE_CURRENT_BINARY_DIR}/cold-data")
set_tests_properties(custody_providers custody_cold_process PROPERTIES
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
