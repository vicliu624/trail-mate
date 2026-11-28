cmake_minimum_required(VERSION 3.20)
project(network_stamp_egress LANGUAGES C CXX)
option(TRAIL_MATE_RNS_SOURCE_ONLY "Exclude separately retained call-integration controls" ON)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
add_executable(network_stamp_call_preparation call_preparation.cpp)
target_compile_features(network_stamp_call_preparation PRIVATE cxx_std_17)
target_include_directories(network_stamp_call_preparation PRIVATE "${REPO}/modules/core_sys/include")
target_compile_options(network_stamp_call_preparation PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(network_stamp_call_preparation PRIVATE -fsanitize=address,undefined)
find_package(OpenSSL REQUIRED)
add_executable(network_stamp_egress_owner owner.cpp "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp")
target_compile_features(network_stamp_egress_owner PRIVATE cxx_std_17)
target_include_directories(network_stamp_egress_owner PRIVATE "${REPO}/modules/core_chat/include")
target_compile_definitions(network_stamp_egress_owner PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_compile_options(network_stamp_egress_owner PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(network_stamp_egress_owner PRIVATE -fsanitize=address,undefined)
target_link_libraries(network_stamp_egress_owner PRIVATE OpenSSL::Crypto)
add_library(network_stamp_linux_compile OBJECT
    "${REPO}/platform/linux/common/src/chat/linux_reticulum_announce.cpp"
    "${REPO}/platform/linux/common/src/chat/linux_reticulum_ingress.cpp"
    "${REPO}/platform/linux/common/src/chat/linux_reticulum_links.cpp"
    "${REPO}/platform/linux/common/src/chat/linux_reticulum_calls.cpp"
    "${REPO}/platform/linux/common/src/chat/linux_reticulum_upload.cpp"
    "${REPO}/platform/linux/common/src/chat/linux_reticulum_network.cpp"
    "${REPO}/platform/linux/common/src/chat/linux_mesh_worker.cpp")
target_compile_features(network_stamp_linux_compile PRIVATE cxx_std_17)
target_compile_definitions(network_stamp_linux_compile PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
file(GLOB MODULE_INCLUDE_DIRS "${REPO}/modules/*/include")
target_include_directories(network_stamp_linux_compile PRIVATE
    ${MODULE_INCLUDE_DIRS}
    "${REPO}/modules/core_chat/generated" "${REPO}/modules/core_chat/third_party/nanopb"
    "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include"
    "${REPO}/modules/core_phone/include" "${REPO}/modules/core_gps/include"
    "${REPO}/third_party/rweather_crypto"
    "${REPO}/platform/linux/common/include" "${REPO}/platform/esp/arduino_common/include")
target_compile_options(network_stamp_linux_compile PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
find_package(SQLite3 REQUIRED)
set(IDENTITY_SOURCES
    "${REPO}/platform/linux/common/src/mesh/linux_reticulum_identity.cpp"
    "${REPO}/platform/linux/common/src/platform/linux/identity_owner_lease.cpp")
foreach(name IN ITEMS keypair sign verify sha512 ge fe sc)
    list(APPEND IDENTITY_SOURCES "${REPO}/modules/core_chat/src/infra/meshcore/crypto/ed25519/${name}.c")
endforeach()
add_executable(network_stamp_linux_announce linux_announce.cpp ${IDENTITY_SOURCES}
    "${REPO}/platform/linux/common/src/chat/linux_reticulum_announce.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp")
target_compile_features(network_stamp_linux_announce PRIVATE cxx_std_17)
target_compile_definitions(network_stamp_linux_announce PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(network_stamp_linux_announce PRIVATE
    "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include" "${REPO}/platform/linux/common/include")
target_compile_options(network_stamp_linux_announce PRIVATE -UNDEBUG -ffunction-sections -fdata-sections -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(network_stamp_linux_announce PRIVATE -Wl,--gc-sections -fsanitize=address,undefined)
target_link_libraries(network_stamp_linux_announce PRIVATE OpenSSL::Crypto SQLite::SQLite3)
add_library(network_stamp_actual_esp_header OBJECT header_compile.cpp)
find_path(TRAIL_MATE_MBEDTLS_INCLUDE mbedtls/sha256.h REQUIRED)
target_compile_features(network_stamp_actual_esp_header PRIVATE cxx_std_17)
target_include_directories(network_stamp_actual_esp_header PRIVATE "${CMAKE_CURRENT_LIST_DIR}/fakes"
    "${TRAIL_MATE_MBEDTLS_INCLUDE}"
    "${REPO}/third_party/rweather_crypto"
    ${MODULE_INCLUDE_DIRS} "${REPO}/modules/core_chat/generated" "${REPO}/modules/core_chat/third_party/nanopb"
    "${REPO}/platform/esp/arduino_common/include" "${REPO}/platform/esp/common/include")
target_compile_definitions(network_stamp_actual_esp_header PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_compile_options(network_stamp_actual_esp_header PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(ESP_FIXTURE_DIR "${CMAKE_CURRENT_BINARY_DIR}/../esp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/generate_esp.py"
    "${REPO}/platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp"
    "${REPO}/platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/lxmf/lxmf_adapter.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${REPO}/platform/esp/arduino_common/src/app_context.cpp"
    "${REPO}/platform/esp/arduino_common/src/chat/infra/mesh_adapter_router.cpp"
    "${REPO}/platform/esp/arduino_common/src/chat/infra/reticulum/reticulum_adapter.cpp")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate_esp.py"
    "${REPO}" "${ESP_FIXTURE_DIR}" COMMAND_ERROR_IS_FATAL ANY)
include("${ESP_FIXTURE_DIR}/source_dependencies.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ESP_PEER_INPUTS})
add_library(network_stamp_actual_esp_methods OBJECT "${ESP_FIXTURE_DIR}/esp_fixture.cpp")
target_compile_features(network_stamp_actual_esp_methods PRIVATE cxx_std_17)
target_compile_definitions(network_stamp_actual_esp_methods PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(network_stamp_actual_esp_methods PRIVATE "${ESP_FIXTURE_DIR}"
    "${CMAKE_CURRENT_LIST_DIR}"
    "${ESP_FIXTURE_DIR}/nvs_ports"
    "${REPO}/third_party/rweather_crypto"
    ${MODULE_INCLUDE_DIRS} "${REPO}/platform/esp/arduino_common/include")
target_compile_options(network_stamp_actual_esp_methods PRIVATE -UNDEBUG -ffunction-sections -fdata-sections -fsanitize=address,undefined -fno-omit-frame-pointer)
set(ESP_CHAT_SOURCES)
foreach(name IN ITEMS lxmf_wire lxmf_incoming_envelope lxmf_delivery_runtime lxmf_delivery_view
    lxmf_payload_view lxmf_peer_directory lxmf_destination_registry lxmf_path_manager lxmf_transport_runtime
    lxmf_announce_projection lxmf_delivery_planner lxmf_delivery_attempt_ledger lxmf_link_manager
    lxmf_link_runtime lxmf_resource_runtime lxmf_resource_wire)
    list(APPEND ESP_CHAT_SOURCES "${REPO}/modules/core_chat/src/infra/lxmf/${name}.cpp")
endforeach()
foreach(name IN ITEMS announce_verifier path_request_wire link_handshake_wire reticulum_wire lxst_call_state_machine lxst_telephony_wire)
    list(APPEND ESP_CHAT_SOURCES "${REPO}/modules/core_chat/src/infra/reticulum/${name}.cpp")
endforeach()
foreach(name IN ITEMS keypair sign verify sha512 ge fe sc)
    list(APPEND ESP_CHAT_SOURCES "${REPO}/modules/core_chat/src/infra/meshcore/crypto/ed25519/${name}.c")
endforeach()
add_executable(network_stamp_actual_esp $<TARGET_OBJECTS:network_stamp_actual_esp_methods>
    "${REPO}/platform/esp/arduino_common/src/chat/infra/store/esp_nvs_lxmf_tickets.cpp"
    "${REPO}/third_party/rweather_crypto/SHA256.cpp"
    "${REPO}/third_party/rweather_crypto/Hash.cpp"
    "${REPO}/third_party/rweather_crypto/Crypto.cpp"
    "${REPO}/modules/core_chat/src/infra/mesh_adapter_router_core.cpp"
    "${REPO}/modules/core_chat/src/infra/mesh_protocol_utils.cpp"
    "${REPO}/platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_lxst_telephony_client.cpp"
    "${REPO}/modules/core_chat/src/infra/rnode/rnode_packet_wire.cpp"
    ${ESP_CHAT_SOURCES} "${REPO}/modules/core_chat/src/infra/mesh_peer_directory_core.cpp"
    "${REPO}/modules/core_sys/src/platform/ui/reticulum_call_runtime.cpp"
    "${REPO}/tests/rns_lxmf_interop/call_runtime_preparation/ports.cpp")
target_compile_features(network_stamp_actual_esp PRIVATE cxx_std_17)
target_compile_definitions(network_stamp_actual_esp PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(network_stamp_actual_esp PRIVATE
    "${ESP_FIXTURE_DIR}/nvs_ports"
    "${REPO}/third_party/rweather_crypto"
    ${MODULE_INCLUDE_DIRS} "${REPO}/platform/esp/arduino_common/include")
target_compile_options(network_stamp_actual_esp PRIVATE -UNDEBUG -ffunction-sections -fdata-sections -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(network_stamp_actual_esp PRIVATE -Wl,--gc-sections -fsanitize=address,undefined)
target_link_libraries(network_stamp_actual_esp PRIVATE OpenSSL::Crypto)
set(BENCH_CRYPTO_SOURCES ${ESP_CHAT_SOURCES})
list(FILTER BENCH_CRYPTO_SOURCES INCLUDE REGEX "/ed25519/")
add_executable(network_stamp_cadence cadence.cpp ${BENCH_CRYPTO_SOURCES}
    "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp")
target_compile_features(network_stamp_cadence PRIVATE cxx_std_17)
target_compile_definitions(network_stamp_cadence PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(network_stamp_cadence PRIVATE "${REPO}/modules/core_chat/include" "${REPO}/platform/linux/common/include")
target_compile_options(network_stamp_cadence PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(network_stamp_cadence PRIVATE -fsanitize=address,undefined)
target_link_libraries(network_stamp_cadence PRIVATE OpenSSL::Crypto)
add_executable(network_stamp_linux_links linux_links.cpp ${ESP_CHAT_SOURCES} ${IDENTITY_SOURCES}
    "${REPO}/modules/core_chat/src/infra/mesh_peer_directory_core.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/audio_call_wire.cpp"
    "${REPO}/platform/linux/common/src/chat/linux_reticulum_links.cpp"
    "${REPO}/platform/linux/common/src/chat/linux_reticulum_requests.cpp"
    "${REPO}/platform/linux/common/src/chat/linux_reticulum_outgoing.cpp"
    "${REPO}/platform/linux/common/src/chat/linux_reticulum_calls.cpp"
    "${REPO}/modules/core_sys/src/platform/ui/reticulum_call_runtime.cpp"
    "${REPO}/tests/rns_lxmf_interop/call_runtime_preparation/ports.cpp")
target_compile_features(network_stamp_linux_links PRIVATE cxx_std_17)
target_compile_definitions(network_stamp_linux_links PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
if(TRAIL_MATE_RNS_SOURCE_ONLY)
    target_compile_definitions(network_stamp_linux_links PRIVATE TRAIL_MATE_RNS_SOURCE_ONLY=1)
endif()
target_include_directories(network_stamp_linux_links PRIVATE ${MODULE_INCLUDE_DIRS} "${REPO}/platform/linux/common/include")
target_compile_options(network_stamp_linux_links PRIVATE -UNDEBUG -ffunction-sections -fdata-sections -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(network_stamp_linux_links PRIVATE -Wl,--gc-sections -fsanitize=address,undefined)
target_link_libraries(network_stamp_linux_links PRIVATE OpenSSL::Crypto SQLite::SQLite3)
