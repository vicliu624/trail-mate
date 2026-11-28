cmake_minimum_required(VERSION 3.20)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(OpenSSL REQUIRED)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
set(ESP "${REPO}/platform/esp/arduino_common")
set(CHAT "${REPO}/modules/core_chat/src")
set(ED "${CHAT}/infra/meshcore/crypto/ed25519")
set(CRYPTO "${REPO}/third_party/rweather_crypto")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/generate.py"
    "${REPO}/tests/rns_lxmf_interop/proof_ingress/generate.py"
    "${REPO}/tests/rns_lxmf_interop/proof_ingress/proof_ingress_review.cpp"
    "${ESP}/src/chat/infra/lxmf/lxmf_adapter.cpp")
add_executable(proof_dispatcher "${CMAKE_CURRENT_BINARY_DIR}/proof_dispatcher.cpp"
    "${CHAT}/infra/lxmf/lxmf_delivery_attempt_ledger.cpp" "${CHAT}/infra/lxmf/lxmf_path_manager.cpp"
    "${CHAT}/infra/lxmf/lxmf_packet_router.cpp" "${CHAT}/infra/lxmf/lxmf_transport_runtime.cpp"
    "${ESP}/src/chat/infra/lxmf/lxmf_runtime_budget.cpp"
    "${CHAT}/infra/reticulum/reticulum_wire.cpp" "${CHAT}/infra/reticulum/interface_access_codec.cpp"
    "${ESP}/src/chat/infra/reticulum/ifac_codec.cpp"
    "${ED}/keypair.c" "${ED}/sign.c" "${ED}/verify.c" "${ED}/sha512.c" "${ED}/ge.c" "${ED}/fe.c" "${ED}/sc.c"
    "${CRYPTO}/SHA256.cpp" "${CRYPTO}/Hash.cpp" "${CRYPTO}/Crypto.cpp")
target_compile_features(proof_dispatcher PRIVATE cxx_std_17)
target_compile_definitions(proof_dispatcher PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(proof_dispatcher PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${REPO}/modules/core_chat/include"
    "${REPO}/modules/core_sys/include" "${ESP}/include" "${CRYPTO}")
target_compile_options(proof_dispatcher PRIVATE -UNDEBUG -fno-omit-frame-pointer
    -fsanitize=address,undefined)
target_link_options(proof_dispatcher PRIVATE -fsanitize=address,undefined)
target_link_libraries(proof_dispatcher PRIVATE OpenSSL::Crypto)
