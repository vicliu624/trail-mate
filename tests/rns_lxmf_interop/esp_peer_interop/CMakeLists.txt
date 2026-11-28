cmake_minimum_required(VERSION 3.20)
project(esp_envelope_review LANGUAGES C CXX)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(OpenSSL REQUIRED)
if(NOT TARGET network_stamp_actual_esp)
    add_subdirectory("${REPO}/tests/rns_lxmf_interop/network_stamp_egress" current_adapter EXCLUDE_FROM_ALL)
endif()
execute_process(COMMAND "${Python3_EXECUTABLE}" "${REPO}/tests/rns_lxmf_interop/network_stamp_egress/generate_esp.py"
    "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}" --peer-legacy COMMAND_ERROR_IS_FATAL ANY)
include("${CMAKE_CURRENT_BINARY_DIR}/source_dependencies.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ESP_PEER_INPUTS})
set(CHAT "${REPO}/modules/core_chat/src")
set(ED "${CHAT}/infra/meshcore/crypto/ed25519")
set(ESP_PEER_COMPONENT_SOURCES
    "${REPO}/platform/linux/common/src/platform/resource_lock.cpp"
    "${CHAT}/infra/lxmf/lxmf_wire.cpp"
    "${CHAT}/infra/lxmf/lxmf_incoming_envelope.cpp"
    "${CHAT}/infra/lxmf/lxmf_delivery_runtime.cpp"
    "${CHAT}/infra/lxmf/lxmf_delivery_view.cpp"
    "${CHAT}/infra/lxmf/lxmf_payload_view.cpp"
    "${CHAT}/infra/lxmf/lxmf_peer_directory.cpp"
    "${CHAT}/infra/lxmf/lxmf_destination_registry.cpp"
    "${CHAT}/infra/lxmf/lxmf_path_manager.cpp"
    "${CHAT}/infra/lxmf/lxmf_transport_runtime.cpp"
    "${CHAT}/infra/lxmf/lxmf_announce_projection.cpp"
    "${CHAT}/infra/lxmf/lxmf_delivery_planner.cpp"
    "${CHAT}/infra/lxmf/lxmf_delivery_attempt_ledger.cpp"
    "${CHAT}/infra/lxmf/lxmf_link_manager.cpp"
    "${CHAT}/infra/lxmf/lxmf_link_runtime.cpp"
    "${CHAT}/infra/lxmf/lxmf_resource_runtime.cpp"
    "${CHAT}/infra/mesh_peer_directory_core.cpp"
    "${CHAT}/infra/reticulum/announce_verifier.cpp"
    "${CHAT}/infra/reticulum/path_request_wire.cpp"
    "${CHAT}/infra/reticulum/link_handshake_wire.cpp"
    "${CHAT}/infra/reticulum/reticulum_wire.cpp"
    "${ED}/keypair.c" "${ED}/sign.c" "${ED}/verify.c" "${ED}/sha512.c" "${ED}/ge.c" "${ED}/fe.c" "${ED}/sc.c")
get_target_property(ESP_CURRENT_SOURCES network_stamp_actual_esp SOURCES)
list(REMOVE_ITEM ESP_CURRENT_SOURCES "$<TARGET_OBJECTS:network_stamp_actual_esp_methods>")
get_target_property(ESP_CURRENT_INCLUDES network_stamp_actual_esp INCLUDE_DIRECTORIES)
get_target_property(ESP_CURRENT_METHOD_INCLUDES network_stamp_actual_esp_methods INCLUDE_DIRECTORIES)
get_target_property(ESP_CURRENT_LIBRARIES network_stamp_actual_esp LINK_LIBRARIES)
add_executable(esp_envelope "${CMAKE_CURRENT_BINARY_DIR}/esp_fixture.cpp" ${ESP_CURRENT_SOURCES})
# Incoming-only fixtures keep their original component closure. They consume
# the raw peer declaration, not the outgoing legacy scenario entry above.
set_property(TARGET esp_envelope PROPERTY TRAIL_MATE_PEER_RUNTIME_SOURCES "${ESP_PEER_COMPONENT_SOURCES}")
target_compile_features(esp_envelope PRIVATE cxx_std_17)
target_compile_definitions(esp_envelope PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(esp_envelope PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}/nvs_ports" ${ESP_CURRENT_INCLUDES} ${ESP_CURRENT_METHOD_INCLUDES}
    "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include"
    "${REPO}/platform/esp/arduino_common/include" "${REPO}/platform/esp/common/include")
target_compile_options(esp_envelope PRIVATE -UNDEBUG -fno-omit-frame-pointer -fsanitize=address,undefined)
target_link_options(esp_envelope PRIVATE -fsanitize=address,undefined)
target_link_libraries(esp_envelope PRIVATE OpenSSL::Crypto ${ESP_CURRENT_LIBRARIES})
get_target_property(ESP_PEER_COMPILED_SOURCES esp_envelope SOURCES)
get_target_property(ESP_PEER_COMPILED_INCLUDES esp_envelope INCLUDE_DIRECTORIES)
string(REPLACE ";" "\n" ESP_PEER_SOURCE_LINES "${ESP_PEER_COMPILED_SOURCES}")
string(REPLACE ";" "\n" ESP_PEER_INCLUDE_LINES "${ESP_PEER_COMPILED_INCLUDES}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/compiled-sources.txt" "${ESP_PEER_SOURCE_LINES}\n")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/compiled-includes.txt" "${ESP_PEER_INCLUDE_LINES}\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/record_compilation.py")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/record_compilation.py"
    "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}/compiled-sources.txt" "${CMAKE_CURRENT_BINARY_DIR}/compiled-includes.txt"
    COMMAND_ERROR_IS_FATAL ANY)
