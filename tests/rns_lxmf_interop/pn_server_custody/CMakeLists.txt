cmake_minimum_required(VERSION 3.20)
project(pn_server_custody LANGUAGES C CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(OpenSSL REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(BZip2 REQUIRED)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/run.py" "${CMAKE_CURRENT_LIST_DIR}/generate.py"
    "${CMAKE_CURRENT_LIST_DIR}/generate_upload_retry.py")
add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../incoming_durability" incoming_fixture EXCLUDE_FROM_ALL)
find_package(Threads REQUIRED)
get_target_property(SOURCES esp_incoming_resource SOURCES)
get_target_property(PN_PEER_BINARY_DIR esp_envelope BINARY_DIR)
list(REMOVE_ITEM SOURCES incoming.cpp)
get_filename_component(INCOMING_DIR "${CMAKE_CURRENT_LIST_DIR}/../incoming_durability" ABSOLUTE)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py"
    "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/incoming_fixture"
    COMMAND_ERROR_IS_FATAL ANY)
add_executable(pn_server_custody main.cpp sd_port.cpp ${SOURCES}
    "${REPO}/third_party/rweather_crypto/SHA256.cpp"
    "${REPO}/third_party/rweather_crypto/Hash.cpp"
    "${REPO}/third_party/rweather_crypto/Crypto.cpp"
    "${REPO}/platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_propagation_server.cpp"
    "${REPO}/platform/esp/arduino_common/src/storage/sd_record_file_io.cpp"
    "${REPO}/platform/esp/common/src/storage/propagation_custody_file_store.cpp")
target_compile_features(pn_server_custody PRIVATE cxx_std_17)
target_compile_definitions(pn_server_custody PRIVATE ESP_PLATFORM G03_RESOURCE_ENTRY
    TRAIL_MATE_HAS_OPENSSL=1 CHAT_SERVICE_EVENT_LOG_ENABLE=0)
target_include_directories(pn_server_custody PRIVATE "${CMAKE_CURRENT_LIST_DIR}/ports"
    "${REPO}/third_party/rweather_crypto"
    "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/incoming_fixture"
    "${CMAKE_CURRENT_BINARY_DIR}/incoming_fixture/peer_fixture"
    "${PN_PEER_BINARY_DIR}"
    "${CMAKE_CURRENT_LIST_DIR}" "${INCOMING_DIR}" "${INCOMING_DIR}/../resource_admission"
    "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include"
    "${REPO}/modules/core_hostlink/include" "${REPO}/modules/core_geocaching/include"
    "${REPO}/platform/linux/common/include" "${REPO}/platform/esp/common/include"
    "${REPO}/platform/esp/arduino_common/include")
target_compile_options(pn_server_custody PRIVATE -UNDEBUG -fno-omit-frame-pointer -fsanitize=address,undefined -fno-pie -fstack-usage)
target_link_options(pn_server_custody PRIVATE -fsanitize=address,undefined -no-pie "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/pn_server_custody.map")
target_link_libraries(pn_server_custody PRIVATE OpenSSL::Crypto SQLite::SQLite3 BZip2::BZip2 Threads::Threads)
set_source_files_properties("${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp"
    PROPERTIES COMPILE_OPTIONS "-UESP_PLATFORM")

# Small normal PN upload retry controls. This target is selected separately;
# it does not rerun the accepted server matrix or inject allocation failures.
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate_upload_retry.py"
    "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
add_executable(pn_upload_retry upload_retry.cpp
    "${REPO}/platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_propagation_client.cpp"
    "${REPO}/platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_propagation_stamp_runtime.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_propagation_runtime.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp"
    "${REPO}/third_party/rweather_crypto/SHA256.cpp"
    "${REPO}/third_party/rweather_crypto/Hash.cpp"
    "${REPO}/third_party/rweather_crypto/Crypto.cpp")
target_compile_features(pn_upload_retry PRIVATE cxx_std_17)
target_compile_definitions(pn_upload_retry PRIVATE ESP_PLATFORM TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(pn_upload_retry PRIVATE "${CMAKE_CURRENT_LIST_DIR}/retry_ports"
    "${CMAKE_CURRENT_LIST_DIR}/ports" "${CMAKE_CURRENT_BINARY_DIR}"
    "${REPO}/third_party/rweather_crypto" "${REPO}/modules/core_chat/include"
    "${REPO}/modules/core_sys/include" "${REPO}/platform/esp/common/include"
    "${REPO}/platform/esp/arduino_common/include")
target_compile_options(pn_upload_retry PRIVATE -UNDEBUG -fno-omit-frame-pointer
    -fsanitize=address,undefined -fno-pie -ffunction-sections -fdata-sections)
target_link_options(pn_upload_retry PRIVATE -fsanitize=address,undefined -no-pie
    -Wl,--gc-sections "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/pn_upload_retry.map")
target_link_libraries(pn_upload_retry PRIVATE OpenSSL::Crypto)
