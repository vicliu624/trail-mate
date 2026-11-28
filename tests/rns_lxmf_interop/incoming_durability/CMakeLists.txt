cmake_minimum_required(VERSION 3.20)
project(incoming_durability LANGUAGES C CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(OpenSSL REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(BZip2 REQUIRED)
# Reuse the independently owned fixture's source list without editing it or
# building its executable. All generated output stays in this target's cache.
if(NOT TARGET esp_envelope)
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../esp_peer_interop" peer_fixture EXCLUDE_FROM_ALL)
endif()
get_target_property(PEER_SOURCE_DIR esp_envelope SOURCE_DIR)
get_target_property(PEER_BINARY_DIR esp_envelope BINARY_DIR)
get_target_property(PEER_SOURCES esp_envelope TRAIL_MATE_PEER_RUNTIME_SOURCES)
if(NOT PEER_SOURCES)
    get_target_property(PEER_SOURCES esp_envelope SOURCES)
endif()
set(PEER_RUNTIME_SOURCES)
get_filename_component(PEER_MAIN "${PEER_SOURCE_DIR}/envelope.cpp" ABSOLUTE)
foreach(PEER_SOURCE IN LISTS PEER_SOURCES)
    get_filename_component(PEER_ABSOLUTE "${PEER_SOURCE}" ABSOLUTE BASE_DIR "${PEER_SOURCE_DIR}")
    if(NOT PEER_ABSOLUTE STREQUAL PEER_MAIN)
        list(APPEND PEER_RUNTIME_SOURCES "${PEER_ABSOLUTE}")
    endif()
endforeach()
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py"
    "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}" "${PEER_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
include("${CMAKE_CURRENT_BINARY_DIR}/source_dependencies.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ESP_PEER_INPUTS})
add_executable(esp_incoming_durability incoming.cpp ${PEER_RUNTIME_SOURCES}
    "${REPO}/modules/core_chat/src/usecase/chat_service.cpp"
    "${REPO}/modules/core_chat/src/domain/chat_model.cpp"
    "${REPO}/modules/core_chat/src/delivery/chat_message_ledger.cpp"
    "${REPO}/modules/core_chat/src/delivery/chat_outbox_service.cpp"
    "${REPO}/modules/core_chat/src/delivery/chat_delivery_message_projection.cpp"
    "${REPO}/modules/core_chat/src/delivery/chat_delivery_send_result_projection.cpp"
    "${REPO}/modules/core_chat/src/delivery/chat_delivery_event_projector.cpp"
    "${REPO}/modules/core_chat/src/delivery/chat_delivery_read_model.cpp"
    "${REPO}/modules/core_chat/src/read/chat_read_state_ledger.cpp"
    "${REPO}/modules/core_chat/src/infra/mesh_protocol_utils.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/lxst_call_state_machine.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_payload_view.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_delivery_view.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_resource_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_propagation_runtime.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_propagation_sync.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_propagation_service_runtime.cpp"
    "${REPO}/modules/core_chat/src/infra/store/ram_store.cpp"
    "${REPO}/modules/core_sys/src/sys/clock.cpp"
    "${REPO}/platform/linux/common/src/chat/linux_sqlite_chat_store.cpp"
    "${REPO}/platform/linux/common/src/platform/linux/runtime_paths.cpp")
target_compile_features(esp_incoming_durability PRIVATE cxx_std_17)
target_compile_definitions(esp_incoming_durability PRIVATE TRAIL_MATE_HAS_OPENSSL=1 CHAT_SERVICE_EVENT_LOG_ENABLE=0)
target_include_directories(esp_incoming_durability PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${PEER_BINARY_DIR}"
    "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include"
    "${REPO}/platform/linux/common/include")
target_compile_options(esp_incoming_durability PRIVATE -UNDEBUG -fno-omit-frame-pointer
    -fsanitize=address,undefined)
target_link_options(esp_incoming_durability PRIVATE -fsanitize=address,undefined)
target_link_libraries(esp_incoming_durability PRIVATE OpenSSL::Crypto SQLite::SQLite3)
get_target_property(INCOMING_SOURCES esp_incoming_durability SOURCES)
add_executable(esp_incoming_resource ${INCOMING_SOURCES})
target_compile_features(esp_incoming_resource PRIVATE cxx_std_17)
target_compile_definitions(esp_incoming_resource PRIVATE ESP_PLATFORM G03_RESOURCE_ENTRY TRAIL_MATE_HAS_OPENSSL=1 CHAT_SERVICE_EVENT_LOG_ENABLE=0)
target_include_directories(esp_incoming_resource PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_LIST_DIR}"
    "${CMAKE_CURRENT_LIST_DIR}/../resource_admission" "${REPO}/modules/core_chat/include"
    "${REPO}/modules/core_sys/include" "${REPO}/platform/linux/common/include")
target_compile_options(esp_incoming_resource PRIVATE -UNDEBUG -fno-omit-frame-pointer -fsanitize=address,undefined)
target_link_options(esp_incoming_resource PRIVATE -fsanitize=address,undefined)
target_link_libraries(esp_incoming_resource PRIVATE OpenSSL::Crypto SQLite::SQLite3 BZip2::BZip2)
set(PN_SOURCES ${INCOMING_SOURCES})
list(REMOVE_ITEM PN_SOURCES incoming.cpp)
add_executable(esp_incoming_pn pn.cpp ${PN_SOURCES})
target_compile_features(esp_incoming_pn PRIVATE cxx_std_17)
target_compile_definitions(esp_incoming_pn PRIVATE ESP_PLATFORM G03_RESOURCE_ENTRY TRAIL_MATE_HAS_OPENSSL=1 CHAT_SERVICE_EVENT_LOG_ENABLE=0)
target_include_directories(esp_incoming_pn PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_LIST_DIR}"
    "${CMAKE_CURRENT_LIST_DIR}/../resource_admission" "${REPO}/modules/core_chat/include"
    "${REPO}/modules/core_sys/include" "${REPO}/platform/linux/common/include")
target_compile_options(esp_incoming_pn PRIVATE -UNDEBUG -fno-omit-frame-pointer -fsanitize=address,undefined)
target_link_options(esp_incoming_pn PRIVATE -fsanitize=address,undefined)
target_link_libraries(esp_incoming_pn PRIVATE OpenSSL::Crypto SQLite::SQLite3 BZip2::BZip2)
# Reticulum cryptography uses the explicit OpenSSL host port. ESP admission,
# ResourceStorage and adapter resource branches stay enabled in their TUs.
set_source_files_properties("${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp" PROPERTIES COMPILE_OPTIONS "-UESP_PLATFORM")
add_executable(incoming_receipt_ledger ledger.cpp)
target_compile_features(incoming_receipt_ledger PRIVATE cxx_std_17)
target_include_directories(incoming_receipt_ledger PRIVATE "${REPO}/modules/core_chat/include")
target_compile_options(incoming_receipt_ledger PRIVATE -UNDEBUG -fno-omit-frame-pointer -fsanitize=address,undefined)
target_link_options(incoming_receipt_ledger PRIVATE -fsanitize=address,undefined)
add_executable(incoming_acceptance acceptance.cpp
    "${REPO}/modules/core_chat/src/usecase/chat_service.cpp"
    "${REPO}/modules/core_chat/src/domain/chat_model.cpp"
    "${REPO}/modules/core_chat/src/delivery/chat_message_ledger.cpp"
    "${REPO}/modules/core_chat/src/delivery/chat_outbox_service.cpp"
    "${REPO}/modules/core_chat/src/delivery/chat_delivery_message_projection.cpp"
    "${REPO}/modules/core_chat/src/delivery/chat_delivery_send_result_projection.cpp"
    "${REPO}/modules/core_chat/src/delivery/chat_delivery_event_projector.cpp"
    "${REPO}/modules/core_chat/src/delivery/chat_delivery_read_model.cpp"
    "${REPO}/modules/core_chat/src/read/chat_read_state_ledger.cpp"
    "${REPO}/modules/core_chat/src/infra/mesh_protocol_utils.cpp"
    "${REPO}/modules/core_chat/src/infra/store/ram_store.cpp"
    "${REPO}/modules/core_sys/src/sys/clock.cpp"
    "${REPO}/platform/linux/common/src/chat/linux_sqlite_chat_store.cpp"
    "${REPO}/platform/linux/common/src/platform/linux/runtime_paths.cpp")
target_compile_features(incoming_acceptance PRIVATE cxx_std_17)
target_compile_definitions(incoming_acceptance PRIVATE CHAT_SERVICE_EVENT_LOG_ENABLE=0)
target_include_directories(incoming_acceptance PRIVATE "${REPO}/modules/core_chat/include"
    "${REPO}/modules/core_sys/include" "${REPO}/platform/linux/common/include")
target_compile_options(incoming_acceptance PRIVATE -UNDEBUG -fno-omit-frame-pointer -fsanitize=address,undefined)
target_link_options(incoming_acceptance PRIVATE -fsanitize=address,undefined)
target_link_libraries(incoming_acceptance PRIVATE SQLite::SQLite3)
