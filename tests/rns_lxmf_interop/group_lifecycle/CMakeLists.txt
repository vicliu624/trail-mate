cmake_minimum_required(VERSION 3.20)
project(group_lifecycle LANGUAGES CXX)
enable_testing()
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(SQLite3 REQUIRED)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/generate.py"
    "${CMAKE_CURRENT_LIST_DIR}/group_lifecycle.cpp"
    "${REPO}/modules/ui_shared/include/ui/presentation_sources/contacts_group_commands.h"
    "${REPO}/modules/ui_shared/include/ui/presentation_sources/runtime_contacts_commands.h"
    "${REPO}/modules/core_sys/include/platform/ui/reticulum_group_keys.h"
    "${REPO}/modules/core_sys/include/platform/ui/reticulum_group_edit.h"
    "${REPO}/modules/core_sys/include/app/app_config_edit.h"
    "${REPO}/modules/core_sys/include/app/config_persistence_runtime.h"
    "${REPO}/modules/ui_shared/src/ui/screens/contacts/contacts_page_components.cpp"
    "${REPO}/platform/linux/common/src/app/linux_app_services.cpp")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}"
    COMMAND_ERROR_IS_FATAL ANY)
add_executable(group_lifecycle group_lifecycle.cpp
    sqlite_fault_port.cpp
    "${REPO}/platform/linux/common/src/platform/linux/runtime_paths.cpp"
    "${REPO}/modules/core_chat/src/infra/mesh_protocol_utils.cpp")
target_include_directories(group_lifecycle PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
    "${REPO}/modules/ui_shared/include"
    "${REPO}/modules/core_sys/include" "${REPO}/modules/core_chat/include"
    "${REPO}/modules/core_gps/include" "${REPO}/platform/linux/common/include")
target_compile_features(group_lifecycle PRIVATE cxx_std_20)
target_compile_definitions(group_lifecycle PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
target_compile_options(group_lifecycle PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(group_lifecycle PRIVATE -fsanitize=address,undefined)
target_link_libraries(group_lifecycle PRIVATE SQLite::SQLite3)

add_executable(group_edit_contract edit_contract.cpp)
target_include_directories(group_edit_contract PRIVATE
    "${REPO}/modules/core_sys/include" "${REPO}/modules/core_chat/include"
    "${REPO}/modules/core_gps/include")
target_compile_features(group_edit_contract PRIVATE cxx_std_17)
target_compile_definitions(group_edit_contract PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
target_compile_options(group_edit_contract PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(group_edit_contract PRIVATE -fsanitize=address,undefined)
add_test(NAME group_edit_contract COMMAND group_edit_contract)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/generate_esp.py"
    "${CMAKE_CURRENT_LIST_DIR}/esp_provider.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/typed_preferences.h"
    "${REPO}/modules/core_sys/include/platform/ui/reticulum_group_metadata.h"
    "${REPO}/modules/core_sys/include/platform/ui/settings_reset_runtime.h"
    "${REPO}/modules/core_sys/include/platform/ui/settings_reset_policy.h"
    "${REPO}/platform/esp/common/include/platform/esp/common/settings_store_impl.h"
    "${REPO}/platform/esp/arduino_common/src/app_context.cpp"
    "${REPO}/platform/esp/arduino_common/src/app_config_store.cpp"
    "${REPO}/platform/esp/arduino_common/src/app_config_sd_tms_runtime.cpp"
    "${REPO}/platform/esp/arduino_common/src/platform_ui_settings_reset_runtime.cpp")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate_esp.py" "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}"
    COMMAND_ERROR_IS_FATAL ANY)
add_executable(group_esp_provider esp_provider.cpp "${REPO}/modules/core_chat/src/infra/mesh_protocol_utils.cpp")
target_include_directories(group_esp_provider PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
    "${REPO}/modules/core_sys/include" "${REPO}/modules/core_chat/include"
    "${REPO}/modules/core_gps/include")
target_compile_features(group_esp_provider PRIVATE cxx_std_20)
target_compile_definitions(group_esp_provider PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
target_compile_options(group_esp_provider PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(group_esp_provider PRIVATE -fsanitize=address,undefined)
add_test(NAME group_esp_provider COMMAND group_esp_provider)
add_test(NAME group_lifecycle_restart COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/run.py"
    --probe "$<TARGET_FILE:group_lifecycle>" --output "${CMAKE_CURRENT_BINARY_DIR}/group-lifecycle-results.json")
