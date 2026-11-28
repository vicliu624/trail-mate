cmake_minimum_required(VERSION 3.20)
project(rns_linux_acceptance LANGUAGES C CXX)
get_filename_component(DEFAULT_SOURCE "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(TRAIL_MATE_SOURCE "${DEFAULT_SOURCE}" CACHE PATH "Trail Mate source snapshot under review")
find_package(OpenSSL REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(ZLIB REQUIRED)
find_package(BZip2 REQUIRED)
set(LINUX_SOURCE "${TRAIL_MATE_SOURCE}/platform/linux/common/src")
set(CHAT_SOURCE "${TRAIL_MATE_SOURCE}/modules/core_chat/src")
file(GLOB ED_SOURCE "${CHAT_SOURCE}/infra/meshcore/crypto/ed25519/*.c")
add_executable(linux_ingress_acceptance linux_ingress_acceptance.cpp
    "${LINUX_SOURCE}/mesh/linux_reticulum_identity.cpp"
    "${LINUX_SOURCE}/platform/linux/identity_owner_lease.cpp"
    "${LINUX_SOURCE}/chat/linux_reticulum_links.cpp"
    "${LINUX_SOURCE}/chat/linux_reticulum_outgoing.cpp"
    "${LINUX_SOURCE}/chat/linux_reticulum_requests.cpp"
    "${LINUX_SOURCE}/chat/linux_reticulum_resources.cpp"
    "${CHAT_SOURCE}/infra/reticulum/reticulum_wire.cpp"
    "${CHAT_SOURCE}/infra/reticulum/link_handshake_wire.cpp"
    "${CHAT_SOURCE}/infra/reticulum/lxst_telephony_wire.cpp"
    "${CHAT_SOURCE}/infra/lxmf/lxmf_wire.cpp"
    "${CHAT_SOURCE}/infra/lxmf/lxmf_link_manager.cpp"
    "${CHAT_SOURCE}/infra/lxmf/lxmf_link_runtime.cpp"
    "${CHAT_SOURCE}/infra/lxmf/lxmf_resource_wire.cpp"
    "${CHAT_SOURCE}/infra/lxmf/lxmf_resource_runtime.cpp"
    "${CHAT_SOURCE}/infra/lxmf/lxmf_incoming_envelope.cpp"
    "${CHAT_SOURCE}/infra/lxmf/lxmf_delivery_runtime.cpp"
    "${CHAT_SOURCE}/infra/lxmf/lxmf_delivery_attempt_ledger.cpp"
    ${ED_SOURCE})
target_compile_features(linux_ingress_acceptance PRIVATE cxx_std_17)
target_compile_definitions(linux_ingress_acceptance PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(linux_ingress_acceptance PRIVATE
    "${TRAIL_MATE_SOURCE}/platform/linux/common/include"
    "${TRAIL_MATE_SOURCE}/modules/core_chat/include"
    "${TRAIL_MATE_SOURCE}/modules/core_sys/include"
    "${CHAT_SOURCE}/infra/meshcore/crypto/ed25519")
target_compile_options(linux_ingress_acceptance PRIVATE -UNDEBUG -ffunction-sections -fdata-sections
    -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(linux_ingress_acceptance PRIVATE -Wl,--gc-sections -fsanitize=address,undefined)
target_link_libraries(linux_ingress_acceptance PRIVATE OpenSSL::Crypto SQLite::SQLite3 ZLIB::ZLIB)
get_target_property(LINUX_GROUP_SOURCES linux_ingress_acceptance SOURCES)
list(REMOVE_ITEM LINUX_GROUP_SOURCES linux_ingress_acceptance.cpp)
add_executable(linux_group_acceptance linux_group_acceptance.cpp ${LINUX_GROUP_SOURCES})
target_compile_features(linux_group_acceptance PRIVATE cxx_std_17)
target_compile_definitions(linux_group_acceptance PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(linux_group_acceptance PRIVATE
    "${TRAIL_MATE_SOURCE}/platform/linux/common/include"
    "${TRAIL_MATE_SOURCE}/modules/core_chat/include"
    "${TRAIL_MATE_SOURCE}/modules/core_sys/include"
    "${CHAT_SOURCE}/infra/meshcore/crypto/ed25519")
target_compile_options(linux_group_acceptance PRIVATE -UNDEBUG -ffunction-sections -fdata-sections
    -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(linux_group_acceptance PRIVATE -Wl,--gc-sections -fsanitize=address,undefined)
target_link_libraries(linux_group_acceptance PRIVATE OpenSSL::Crypto SQLite::SQLite3 ZLIB::ZLIB BZip2::BZip2)
