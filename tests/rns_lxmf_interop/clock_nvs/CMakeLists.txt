cmake_minimum_required(VERSION 3.20)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/generate.py"
    "${REPO}/platform/esp/common/include/platform/esp/common/settings_store_impl.h")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}"
    COMMAND_ERROR_IS_FATAL ANY)
add_executable(clock_nvs main.cpp)
target_compile_features(clock_nvs PRIVATE cxx_std_17)
target_include_directories(clock_nvs PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${REPO}/modules/core_sys/include")
target_compile_options(clock_nvs PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(clock_nvs PRIVATE -fsanitize=address,undefined)

add_test(NAME clock_nvs COMMAND clock_nvs)
