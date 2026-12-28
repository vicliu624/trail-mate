cmake_minimum_required(VERSION 3.16)
project(esp_chat_store LANGUAGES CXX)
enable_testing()
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(ESP "${ROOT}/platform/esp/arduino_common")
add_executable(esp_chat_store_test test_sd_store.cpp
    ../team_position_store/fake_sd_runtime.cpp
    "${ESP}/src/chat/infra/store/sd_store.cpp"
    "${ESP}/src/chat/infra/store/protocol_chat_codec.cpp"
    "${ESP}/src/chat/infra/store/fixed_slot_journal.cpp")
target_compile_features(esp_chat_store_test PRIVATE cxx_std_17)
target_compile_definitions(esp_chat_store_test PRIVATE ARDUINO=1)
target_compile_options(esp_chat_store_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_include_directories(esp_chat_store_test PRIVATE ../peer_store_recovery/stubs
    "${ESP}/include" "${ROOT}/platform/esp/common/include"
    "${ROOT}/modules/core_sys/include" "${ROOT}/modules/core_chat/include")
add_test(NAME esp_chat_store COMMAND esp_chat_store_test)

add_executable(esp_chat_notification_test test_notice.cpp)
target_compile_features(esp_chat_notification_test PRIVATE cxx_std_17)
target_compile_options(esp_chat_notification_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_include_directories(esp_chat_notification_test PRIVATE stubs ../peer_store_recovery/stubs
    "${ESP}/include" "${ROOT}/platform/esp/common/include"
    "${ROOT}/modules/core_sys/include" "${ROOT}/modules/core_chat/include"
    "${ROOT}/modules/ui_presentation/include" "${ROOT}/modules/ui_shared/include"
    "${ROOT}/modules/core_team/include")
add_test(NAME esp_chat_notification COMMAND esp_chat_notification_test)

set(CHAT "${ROOT}/modules/core_chat/src")
add_executable(idf_committed_chat_test test_idf_committed_chat.cpp
    "${ESP}/src/chat/infra/chat_event_bus_bridge.cpp" "${ESP}/src/sys/event_bus.cpp"
    "${ROOT}/modules/core_sys/src/sys/clock.cpp" "${CHAT}/domain/chat_model.cpp"
    "${CHAT}/delivery/chat_delivery_event_projector.cpp" "${CHAT}/delivery/chat_delivery_read_model.cpp"
    "${CHAT}/delivery/chat_message_ledger.cpp" "${CHAT}/delivery/chat_outbox_service.cpp"
    "${CHAT}/delivery/chat_delivery_send_result_projection.cpp" "${CHAT}/delivery/chat_delivery_message_projection.cpp"
    "${CHAT}/infra/mesh_protocol_utils.cpp" "${CHAT}/infra/store/ram_store.cpp"
    "${CHAT}/read/chat_read_state_ledger.cpp" "${CHAT}/usecase/chat_service.cpp")
target_compile_features(idf_committed_chat_test PRIVATE cxx_std_17)
target_compile_options(idf_committed_chat_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_compile_definitions(idf_committed_chat_test PRIVATE ESP_PLATFORM=1)
target_include_directories(idf_committed_chat_test PRIVATE stubs ../peer_store_recovery/stubs
    "${ESP}/include" "${ROOT}/platform/esp/common/include"
    "${ROOT}/modules/core_sys/include" "${ROOT}/modules/core_chat/include"
    "${ROOT}/modules/core_mesh/include" "${ROOT}/modules/core_team/include")
add_test(NAME idf_committed_chat COMMAND idf_committed_chat_test)
