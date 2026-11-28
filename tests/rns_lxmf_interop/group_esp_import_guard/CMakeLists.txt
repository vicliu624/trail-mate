cmake_minimum_required(VERSION 3.20)
project(group_esp_import_guard LANGUAGES C CXX)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_subdirectory("${REPO}/tests/hostlink" "${CMAKE_CURRENT_BINARY_DIR}/hostlink" EXCLUDE_FROM_ALL)
get_target_property(PORT_SOURCES tms_complete_interop_cli SOURCES)
list(FILTER PORT_SOURCES EXCLUDE REGEX "tms_config_interop_cli.cpp$")
list(TRANSFORM PORT_SOURCES PREPEND "${REPO}/tests/hostlink/" REGEX "^[^/].*\\.cpp$")
# Only the relative desktop port source needs rebasing; production paths are absolute.
get_target_property(PORT_INCLUDES tms_complete_interop_cli INCLUDE_DIRECTORIES)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/generate.py"
    "${REPO}/platform/esp/arduino_common/src/chat/infra/store/fixed_slot_journal.cpp")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}"
    COMMAND_ERROR_IS_FATAL ANY)
add_executable(group_esp_import_guard main.cpp ${PORT_SOURCES})
target_include_directories(group_esp_import_guard BEFORE PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/ports" "${CMAKE_CURRENT_BINARY_DIR}" ${PORT_INCLUDES})
target_compile_features(group_esp_import_guard PRIVATE cxx_std_17)
target_compile_definitions(group_esp_import_guard PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
target_compile_options(group_esp_import_guard PRIVATE -UNDEBUG -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
target_link_options(group_esp_import_guard PRIVATE -fsanitize=address,undefined)
enable_testing()
add_test(NAME group_esp_import_guard COMMAND group_esp_import_guard)
