cmake_minimum_required(VERSION 3.20)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(OpenSSL REQUIRED)
set(ESP "${REPO}/platform/esp/arduino_common")
set(ED "${REPO}/modules/core_chat/src/infra/meshcore/crypto/ed25519")
set(CRYPTO "${REPO}/third_party/rweather_crypto")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${REPO}/tests/reticulum_gateway/CMakeLists.txt"
    "${REPO}/tests/reticulum_gateway/test_gateway.cpp"
    "${REPO}/tests/rns_lxmf_interop/proof_admission_probe.cpp"
    "${ESP}/src/chat/infra/reticulum/reticulum_interfaces.cpp"
    "${ESP}/include/platform/esp/arduino_common/chat/infra/reticulum/reticulum_interfaces.h"
    "${ESP}/src/chat/infra/lxmf/lxmf_adapter.cpp" "${ESP}/src/chat/infra/lxmf/lxmf_identity.cpp")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}"
    RESULT_VARIABLE generated COMMAND_ERROR_IS_FATAL ANY)
add_library(proof_ingress_crypto STATIC "${CRYPTO}/SHA256.cpp" "${CRYPTO}/Hash.cpp" "${CRYPTO}/Crypto.cpp")
target_include_directories(proof_ingress_crypto PUBLIC "${CRYPTO}")
add_executable(proof_ingress_review proof_ingress_review.cpp
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_delivery_attempt_ledger.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/interface_access_codec.cpp"
    "${ESP}/src/chat/infra/reticulum/ifac_codec.cpp"
    "${ED}/keypair.c" "${ED}/sign.c" "${ED}/verify.c" "${ED}/sha512.c" "${ED}/ge.c" "${ED}/fe.c" "${ED}/sc.c")
target_compile_features(proof_ingress_review PRIVATE cxx_std_17)
target_compile_definitions(proof_ingress_review PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(proof_ingress_review PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
    "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include" "${ESP}/include")
target_compile_options(proof_ingress_review PRIVATE -UNDEBUG -fno-omit-frame-pointer
    -fsanitize=address,undefined)
target_link_options(proof_ingress_review PRIVATE -fsanitize=address,undefined)
target_link_libraries(proof_ingress_review PRIVATE OpenSSL::Crypto proof_ingress_crypto)
