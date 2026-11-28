cmake_minimum_required(VERSION 3.20)
project(reticulum_gateway LANGUAGES C CXX)
enable_testing()
set(REPO "${CMAKE_CURRENT_LIST_DIR}/../..")
set(SOURCE_FILE "${REPO}/platform/esp/arduino_common/src/chat/infra/reticulum/reticulum_interfaces.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SOURCE_FILE}")
file(READ "${SOURCE_FILE}" SOURCE)
function(extract_between START END OUTPUT)
    string(FIND "${SOURCE}" "${START}" FIRST)
    if(FIRST LESS 0)
        message(FATAL_ERROR "Gateway extraction start changed")
    endif()
    string(SUBSTRING "${SOURCE}" ${FIRST} -1 TAIL)
    string(FIND "${TAIL}" "${END}" LENGTH)
    if(LENGTH LESS 0)
        message(FATAL_ERROR "Gateway extraction end changed")
    endif()
    string(SUBSTRING "${TAIL}" 0 ${LENGTH} BODY)
    set(${OUTPUT} "${BODY}" PARENT_SCOPE)
endfunction()
extract_between("void WifiGatewayReticulumInterface::stop()" "bool WifiGatewayReticulumInterface::connected()" STOP)
extract_between("void WifiGatewayReticulumInterface::markSocketOnline()" "bool WifiGatewayReticulumInterface::ensureSocket()" ONLINE)
extract_between("bool WifiGatewayReticulumInterface::ensureSocket()" "void WifiGatewayReticulumInterface::readAvailable()" CONNECT)
extract_between("void WifiGatewayReticulumInterface::maintain()" "bool WifiGatewayReticulumInterface::isConfigured()" MAINTAIN)
extract_between("void ReticulumInterfaceSet::maintain(" "bool ReticulumInterfaceSet::hasReadyInterface()" SELECT)
extract_between("void WifiGatewayReticulumInterface::readAvailable()" "void WifiGatewayReticulumInterface::feedHdlcByte(" RECEIVE)
extract_between("void WifiGatewayReticulumInterface::applyConfig(" "void WifiGatewayReticulumInterface::setTransportEnabled(" CONFIGURE)
extract_between("bool ReticulumInterfaceSet::canReplaceDiscoveredGateway(" "void ReticulumInterfaceSet::setWifiTransportEnabled(" DISCOVERED)
extract_between("bool WifiGatewayReticulumInterface::sendPacket(" "bool WifiGatewayReticulumInterface::pollPacket(" SEND)
extract_between("void WifiGatewayReticulumInterface::feedHdlcByte(" "void WifiGatewayReticulumInterface::enqueueFrame(" FRAME)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/gateway_actual.inc" "${STOP}\n${ONLINE}\n${CONNECT}\n${MAINTAIN}\n${SELECT}\n${RECEIVE}\n${CONFIGURE}\n${DISCOVERED}\n${SEND}\n${FRAME}")
add_executable(reticulum_gateway test_gateway.cpp)
target_compile_features(reticulum_gateway PRIVATE cxx_std_17)
target_include_directories(reticulum_gateway PRIVATE "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include" "${CMAKE_CURRENT_BINARY_DIR}")
if(MSVC)
    target_compile_options(reticulum_gateway PRIVATE /UNDEBUG)
else()
    target_compile_options(reticulum_gateway PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME reticulum_gateway COMMAND reticulum_gateway)

add_executable(reticulum_discovery test_discovery.cpp
    "${REPO}/modules/core_chat/src/infra/reticulum/interface_discovery.cpp")
target_compile_features(reticulum_discovery PRIVATE cxx_std_17)
target_include_directories(reticulum_discovery PRIVATE "${REPO}/modules/core_chat/include")
if(MSVC)
    target_compile_options(reticulum_discovery PRIVATE /UNDEBUG)
else()
    target_compile_options(reticulum_discovery PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME reticulum_discovery COMMAND reticulum_discovery)

# Use the same pinned SHA-256 implementation as ESP-IDF firmware. An existing
# checkout can still be supplied for compatibility verification.
set(TRAIL_MATE_CRYPTO_SOURCE_DIR "" CACHE PATH "Directory containing Crypto SHA256.cpp")
if(NOT TRAIL_MATE_CRYPTO_SOURCE_DIR)
    set(TRAIL_MATE_CRYPTO_SOURCE_DIR "${REPO}/third_party/rweather_crypto")
endif()
add_library(reticulum_discovery_crypto STATIC
    "${TRAIL_MATE_CRYPTO_SOURCE_DIR}/SHA256.cpp"
    "${TRAIL_MATE_CRYPTO_SOURCE_DIR}/Hash.cpp"
    "${TRAIL_MATE_CRYPTO_SOURCE_DIR}/Crypto.cpp")
target_include_directories(reticulum_discovery_crypto PUBLIC "${TRAIL_MATE_CRYPTO_SOURCE_DIR}")
add_executable(reticulum_discovery_stamp test_discovery_stamp.cpp
    "${REPO}/platform/esp/arduino_common/src/chat/infra/reticulum/discovery_stamp_verifier.cpp")
target_compile_features(reticulum_discovery_stamp PRIVATE cxx_std_17)
target_compile_definitions(reticulum_discovery_stamp PRIVATE ESP_PLATFORM)
target_include_directories(reticulum_discovery_stamp PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/fakes" "${REPO}/platform/esp/arduino_common/include")
target_link_libraries(reticulum_discovery_stamp PRIVATE reticulum_discovery_crypto)
if(MSVC)
    target_compile_options(reticulum_discovery_stamp PRIVATE /UNDEBUG)
else()
    target_compile_options(reticulum_discovery_stamp PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME reticulum_discovery_stamp COMMAND reticulum_discovery_stamp)

add_executable(reticulum_native_discovery test_native_discovery.cpp
    "${REPO}/platform/esp/arduino_common/src/chat/infra/reticulum/native_gateway_discovery.cpp"
    "${REPO}/platform/esp/arduino_common/src/chat/infra/reticulum/discovery_stamp_verifier.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/interface_discovery.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp")
target_compile_features(reticulum_native_discovery PRIVATE cxx_std_17)
target_compile_definitions(reticulum_native_discovery PRIVATE TRAIL_MATE_RETICULUM_HASH_ONLY)
target_include_directories(reticulum_native_discovery PRIVATE
    "${REPO}/platform/esp/arduino_common/include" "${REPO}/modules/core_chat/include")
target_link_libraries(reticulum_native_discovery PRIVATE reticulum_discovery_crypto)
if(MSVC)
    target_compile_options(reticulum_native_discovery PRIVATE /UNDEBUG)
else()
    target_compile_options(reticulum_native_discovery PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME reticulum_native_discovery COMMAND reticulum_native_discovery)

set(PATH_SOURCE "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_path_manager.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PATH_SOURCE}")
file(READ "${PATH_SOURCE}" SOURCE)
extract_between("void PathManager::retireInterface(" "LinkRelayEntry& PathManager::upsertLinkRelay(" RETIRE)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/path_retirement.inc" "${RETIRE}")
add_executable(reticulum_path_retirement test_path_retirement.cpp)
target_compile_features(reticulum_path_retirement PRIVATE cxx_std_17)
target_include_directories(reticulum_path_retirement PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
if(MSVC)
    target_compile_options(reticulum_path_retirement PRIVATE /UNDEBUG)
else()
    target_compile_options(reticulum_path_retirement PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME reticulum_path_retirement COMMAND reticulum_path_retirement)

add_executable(reticulum_gateway_persistence test_gateway_persistence.cpp
    "${REPO}/platform/esp/arduino_common/src/chat/infra/reticulum/gateway_persistence.cpp")
target_compile_features(reticulum_gateway_persistence PRIVATE cxx_std_17)
target_include_directories(reticulum_gateway_persistence PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/storage_fakes" "${REPO}/platform/esp/arduino_common/include"
    "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include")
target_link_libraries(reticulum_gateway_persistence PRIVATE reticulum_discovery_crypto)
if(MSVC)
    target_compile_options(reticulum_gateway_persistence PRIVATE /UNDEBUG)
else()
    target_compile_options(reticulum_gateway_persistence PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME reticulum_gateway_persistence COMMAND reticulum_gateway_persistence)

add_executable(reticulum_gateway_candidates test_gateway_candidates.cpp)
target_compile_features(reticulum_gateway_candidates PRIVATE cxx_std_17)
target_include_directories(reticulum_gateway_candidates PRIVATE
    "${REPO}/platform/esp/arduino_common/include" "${REPO}/modules/core_chat/include")
target_link_libraries(reticulum_gateway_candidates PRIVATE reticulum_discovery_crypto)
if(MSVC)
    target_compile_options(reticulum_gateway_candidates PRIVATE /UNDEBUG)
else()
    target_compile_options(reticulum_gateway_candidates PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME reticulum_gateway_candidates COMMAND reticulum_gateway_candidates)

set(ED25519_DIR "${REPO}/modules/core_chat/src/infra/meshcore/crypto/ed25519")
target_sources(reticulum_gateway PRIVATE
    "${REPO}/modules/core_chat/src/infra/reticulum/interface_access_codec.cpp"
    "${REPO}/platform/esp/arduino_common/src/chat/infra/reticulum/ifac_codec.cpp"
    ${ED25519_DIR}/keypair.c ${ED25519_DIR}/sign.c ${ED25519_DIR}/sha512.c
    ${ED25519_DIR}/ge.c ${ED25519_DIR}/fe.c ${ED25519_DIR}/sc.c)
target_include_directories(reticulum_gateway PRIVATE "${REPO}/platform/esp/arduino_common/include")
target_link_libraries(reticulum_gateway PRIVATE reticulum_discovery_crypto)
add_executable(reticulum_ifac test_ifac.cpp
    "${REPO}/platform/esp/arduino_common/src/chat/infra/reticulum/ifac_codec.cpp"
    ${ED25519_DIR}/keypair.c ${ED25519_DIR}/sign.c ${ED25519_DIR}/sha512.c
    ${ED25519_DIR}/ge.c ${ED25519_DIR}/fe.c ${ED25519_DIR}/sc.c)
target_compile_features(reticulum_ifac PRIVATE cxx_std_17)
target_compile_definitions(reticulum_ifac PRIVATE ESP_PLATFORM)
target_include_directories(reticulum_ifac PRIVATE "${CMAKE_CURRENT_LIST_DIR}/fakes"
    "${REPO}/platform/esp/arduino_common/include" "${REPO}/modules/core_chat/include")
target_link_libraries(reticulum_ifac PRIVATE reticulum_discovery_crypto)
if(MSVC)
    target_compile_options(reticulum_ifac PRIVATE /UNDEBUG)
else()
    target_compile_options(reticulum_ifac PRIVATE -UNDEBUG -Wall -Wextra)
endif()
target_sources(reticulum_ifac PRIVATE
    "${REPO}/modules/core_chat/src/infra/reticulum/interface_access_codec.cpp")
add_test(NAME reticulum_ifac COMMAND reticulum_ifac "${CMAKE_CURRENT_LIST_DIR}/ifac_vectors.tsv")

set(NETWORK_SOURCE "${REPO}/platform/esp/arduino_common/src/platform_ui_reticulum_network_config_runtime.cpp")
set(TMS_SOURCE "${REPO}/platform/esp/arduino_common/src/app_config_tms_settings_extension.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${NETWORK_SOURCE}" "${TMS_SOURCE}")
file(READ "${NETWORK_SOURCE}" SOURCE)
extract_between("bool bounded_text(" "void reset_config(" NETWORK_HELPERS)
extract_between("bool validate_config(" "void activate(" NETWORK_VALIDATE)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/network_validation.inc" "#include \"chat/domain/reticulum_network_validation.h\"\n${NETWORK_HELPERS}\n${NETWORK_VALIDATE}")
file(READ "${TMS_SOURCE}" SOURCE)
extract_between("constexpr std::size_t kNetworkInterfaceFieldCount" "struct ParseState" TMS_CONSTANTS)
extract_between("tms::RecordConsumeResult consume_network_record(" "bool write_i32_setting(" TMS_NETWORK)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/network_tms.inc" "#include \"app/reticulum_network_records.h\"\n${TMS_CONSTANTS}\n${TMS_NETWORK}")
add_executable(reticulum_access_config test_access_config.cpp
    "${REPO}/modules/core_sys/src/app/tms_config_codec.cpp"
    "${REPO}/modules/core_chat/src/infra/mesh_protocol_utils.cpp")
target_compile_features(reticulum_access_config PRIVATE cxx_std_17)
target_compile_definitions(reticulum_access_config PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
target_include_directories(reticulum_access_config PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
    "${REPO}/modules/core_sys/include" "${REPO}/modules/core_chat/include" "${REPO}/modules/core_gps/include")
if(MSVC)
    target_compile_options(reticulum_access_config PRIVATE /UNDEBUG)
else()
    target_compile_options(reticulum_access_config PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME reticulum_access_config COMMAND reticulum_access_config)

set(DISPATCH_SOURCE "${REPO}/platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${DISPATCH_SOURCE}")
file(READ "${DISPATCH_SOURCE}" SOURCE)
extract_between("void LxmfAdapter::maintainGatewayDiscovery()" "bool LxmfAdapter::networkStampContextCurrent()" HANDOFF)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/gateway_handoff_actual.inc" "${HANDOFF}")
add_executable(reticulum_gateway_handoff test_gateway_handoff.cpp)
target_compile_features(reticulum_gateway_handoff PRIVATE cxx_std_17)
target_include_directories(reticulum_gateway_handoff PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
if(MSVC)
    target_compile_options(reticulum_gateway_handoff PRIVATE /UNDEBUG)
else()
    target_compile_options(reticulum_gateway_handoff PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME reticulum_gateway_handoff COMMAND reticulum_gateway_handoff)
extract_between("bool LxmfAdapter::dispatchLxmfPayload(" "const LxmfAdapter::PropagationPeerState*" DISPATCH)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/dispatch_actual.inc" "${DISPATCH}")
add_executable(reticulum_dispatch_status test_dispatch_status.cpp
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_delivery_planner.cpp")
target_compile_features(reticulum_dispatch_status PRIVATE cxx_std_17)
target_include_directories(reticulum_dispatch_status PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
    "${REPO}/modules/core_chat/include" "${REPO}/platform/esp/arduino_common/include")
if(MSVC)
    target_compile_options(reticulum_dispatch_status PRIVATE /UNDEBUG)
else()
    target_compile_options(reticulum_dispatch_status PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME reticulum_dispatch_status COMMAND reticulum_dispatch_status)

# Exercise the embedded ingestor, real signature port and shared projection.
# Only Serial and carrier type declarations substitute for hardware headers.
set(IDENTITY_SOURCE "${REPO}/platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_identity.cpp")
set(CARRIER_HEADER "${REPO}/platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/reticulum/reticulum_interfaces.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${IDENTITY_SOURCE}" "${CARRIER_HEADER}")
file(READ "${IDENTITY_SOURCE}" SOURCE)
extract_between("bool LxmfIdentity::verify(" "bool LxmfIdentity::deriveSharedSecret(" VERIFY_ANNOUNCE_SIGNATURE)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/announce_verify_actual.inc" "${VERIFY_ANNOUNCE_SIGNATURE}")
file(READ "${CARRIER_HEADER}" SOURCE)
extract_between("enum class InterfaceKind" "constexpr InterfaceId kLoRaInterfaceId" CARRIER_TYPES)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/announce_fakes/platform/esp/arduino_common/chat/infra/reticulum/reticulum_interfaces.h"
    "#pragma once\n#include <cstdint>\nnamespace chat::reticulum::interfaces {\n${CARRIER_TYPES}\n}\n")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/announce_fakes/Arduino.h"
    "#pragma once\nstruct AnnounceTestConsole { int printf(const char*, ...) { return 0; } };\ninline AnnounceTestConsole Serial;\n")
add_executable(reticulum_announce_restore test_announce_restore.cpp
    "${REPO}/platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_announce_ingestor.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_announce_projection.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_destination_registry.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_path_manager.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_transport_runtime.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/announce_verifier.cpp"
    ${ED25519_DIR}/keypair.c ${ED25519_DIR}/sign.c ${ED25519_DIR}/verify.c
    ${ED25519_DIR}/sha512.c ${ED25519_DIR}/ge.c ${ED25519_DIR}/fe.c ${ED25519_DIR}/sc.c)
target_compile_features(reticulum_announce_restore PRIVATE cxx_std_17)
target_compile_definitions(reticulum_announce_restore PRIVATE ARDUINO=1 TRAIL_MATE_RETICULUM_HASH_ONLY=1)
target_include_directories(reticulum_announce_restore PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/announce_fakes" "${CMAKE_CURRENT_BINARY_DIR}"
    "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include"
    "${REPO}/platform/esp/arduino_common/include" "${REPO}/platform/esp/common/include")
if(MSVC)
    target_compile_options(reticulum_announce_restore PRIVATE /UNDEBUG)
else()
    target_compile_options(reticulum_announce_restore PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME reticulum_announce_restore COMMAND reticulum_announce_restore)
set_tests_properties(reticulum_announce_restore PROPERTIES TIMEOUT 30)

# Actual carrier boundaries with software radio/socket ports. The IFAC codec,
# RNode framing and the extracted carrier declarations/methods remain real.
if(UNIX)
file(READ "${REPO}/platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/reticulum/reticulum_interfaces.h" CARRIER_HEADER)
function(carrier_declaration FIRST LAST OUTPUT)
    string(FIND "${CARRIER_HEADER}" "${FIRST}" START)
    string(SUBSTRING "${CARRIER_HEADER}" ${START} -1 TAIL)
    string(FIND "${TAIL}" "${LAST}" LENGTH)
    if(START LESS 0 OR LENGTH LESS 0)
        message(FATAL_ERROR "Actual carrier declaration boundary changed")
    endif()
    string(SUBSTRING "${TAIL}" 0 ${LENGTH} BODY)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${OUTPUT}" "${BODY}")
endfunction()
carrier_declaration("enum class InterfaceKind" "class WifiGatewayReticulumInterface" carrier_lora_decl.inc)
carrier_declaration("class AutoReticulumInterface" "class ReticulumInterfaceSet" carrier_auto_decl.inc)
file(READ "${SOURCE_FILE}" SOURCE)
extract_between("LoRaReticulumInterface::LoRaReticulumInterface(" "WifiGatewayReticulumInterface::WifiGatewayReticulumInterface(" CARRIER_LORA)
extract_between("AutoReticulumInterface::AutoReticulumInterface(" "void AutoReticulumInterface::setTransportEnabled(" CARRIER_AUTO_CONFIG)
extract_between("bool AutoReticulumInterface::sendPacketOn(" "bool AutoReticulumInterface::pollPacket(" CARRIER_AUTO_SEND)
extract_between("void AutoReticulumInterface::receiveData()" "void AutoReticulumInterface::cullPeers(" CARRIER_AUTO_RX)
extract_between("void AutoReticulumInterface::stop()" "bool AutoReticulumInterface::ensureSockets()" CARRIER_AUTO_STOP)
extract_between("void AutoReticulumInterface::closeSockets()" "void AutoReticulumInterface::calculateDiscoveryIdentity()" CARRIER_AUTO_CLOSE)
extract_between("AutoReticulumInterface::Peer* AutoReticulumInterface::findPeer(" "ReticulumInterfaceSet::ReticulumInterfaceSet(" CARRIER_AUTO_PEER)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/carrier_actual.inc" "${CARRIER_LORA}\n${CARRIER_AUTO_CONFIG}\n${CARRIER_AUTO_SEND}\n${CARRIER_AUTO_RX}\n${CARRIER_AUTO_STOP}\n${CARRIER_AUTO_CLOSE}\n${CARRIER_AUTO_PEER}")
set(CARRIER_PORTS "${CMAKE_CURRENT_BINARY_DIR}/carrier_ports")
file(MAKE_DIRECTORY "${CARRIER_PORTS}/board")
file(WRITE "${CARRIER_PORTS}/board/LoraBoard.h" [=[
#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>
class LoraBoard {
public:
    bool online = true, fail_tx = false;
    std::vector<std::vector<uint8_t>> frames;
    bool isRadioOnline() const { return online; }
    void configureLoraRadio(float, float, uint8_t, uint8_t, int8_t, uint16_t, uint8_t, uint8_t) {}
    int transmitRadio(const uint8_t* bytes, size_t size) {
        if (fail_tx) return -1;
        frames.emplace_back(bytes, bytes + size);
        return 0;
    }
    void startRadioReceive() {}
};
]=])
file(WRITE "${CARRIER_PORTS}/esp_random.h" "#pragma once\n")
file(WRITE "${CARRIER_PORTS}/esp_heap_caps.h" [=[
#pragma once
#include <cstdlib>
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define MALLOC_CAP_INTERNAL 4
inline void* heap_caps_malloc_prefer(size_t size, int, ...) { return std::malloc(size); }
inline void heap_caps_free(void* pointer) { std::free(pointer); }
]=])
add_executable(reticulum_carrier_ifac test_carrier_ifac.cpp
    "${TRAIL_MATE_CRYPTO_SOURCE_DIR}/SHA256.cpp"
    "${TRAIL_MATE_CRYPTO_SOURCE_DIR}/Hash.cpp"
    "${TRAIL_MATE_CRYPTO_SOURCE_DIR}/Crypto.cpp"
    "${REPO}/platform/esp/arduino_common/src/chat/infra/rnode/rnode_adapter.cpp"
    "${REPO}/modules/core_chat/src/infra/rnode/rnode_packet_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/interface_access_codec.cpp"
    "${REPO}/platform/esp/arduino_common/src/chat/infra/reticulum/ifac_codec.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp"
    ${ED25519_DIR}/keypair.c ${ED25519_DIR}/sign.c ${ED25519_DIR}/verify.c
    ${ED25519_DIR}/sha512.c ${ED25519_DIR}/ge.c ${ED25519_DIR}/fe.c ${ED25519_DIR}/sc.c)
target_compile_features(reticulum_carrier_ifac PRIVATE cxx_std_17)
target_compile_definitions(reticulum_carrier_ifac PRIVATE TRAIL_MATE_RETICULUM_HASH_ONLY=1)
target_include_directories(reticulum_carrier_ifac PRIVATE "${CARRIER_PORTS}" "${CMAKE_CURRENT_BINARY_DIR}"
    "${TRAIL_MATE_CRYPTO_SOURCE_DIR}"
    "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include"
    "${REPO}/platform/esp/arduino_common/include" "${REPO}/platform/esp/common/include")
target_compile_options(reticulum_carrier_ifac PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie)
target_link_options(reticulum_carrier_ifac PRIVATE -fsanitize=address,undefined -no-pie)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${REPO}/platform/esp/arduino_common/include/platform/esp/arduino_common/chat/infra/reticulum/reticulum_interfaces.h")
endif()
