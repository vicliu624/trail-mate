cmake_minimum_required(VERSION 3.20)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(ADAPTER "${REPO}/platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp")
set(CHAT_UI "${REPO}/modules/ui_shared/src/ui/screens/chat/chat_ui_controller.cpp")
set(ACTION_SINK "${REPO}/modules/ui_shared/src/ui/presentation_sources/runtime_chat_action_sink.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ADAPTER}" "${CHAT_UI}" "${ACTION_SINK}")
function(extract_discovery path first last output)
    file(READ "${path}" source)
    string(FIND "${source}" "${first}" start)
    if(start LESS 0)
        message(FATAL_ERROR "Missing production discovery entry ${first}")
    endif()
    string(SUBSTRING "${source}" ${start} -1 tail)
    string(FIND "${tail}" "${last}" length)
    if(length LESS 0)
        message(FATAL_ERROR "Missing production discovery boundary ${last}")
    endif()
    string(SUBSTRING "${tail}" 0 ${length} body)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${output}" "${body}")
endfunction()
extract_discovery("${ADAPTER}" "bool LxmfAdapter::sendPathRequest(PeerInfo&" "bool LxmfAdapter::shouldRequestPath(" requests.inc)
extract_discovery("${ADAPTER}" "void LxmfAdapter::pumpNetworkStampEgress(" "reticulum::NetworkEgressState LxmfAdapter::prepareNetworkLinkKeys(" stamp_pump.inc)
extract_discovery("${ADAPTER}" "bool LxmfAdapter::routeAndSendPacket(" "bool LxmfAdapter::sendCachedAnnounceResponse(" route.inc)
extract_discovery("${CHAT_UI}" "void UiController::handleComposeSendDone(" "void UiController::refreshUnreadCounts()" compose_done.inc)
extract_discovery("${CHAT_UI}" "const char* local_text_send_failure_message(" "const char* reticulum_ping_failure_message(" send_feedback.inc)
extract_discovery("${ACTION_SINK}" "ui::UiActionFailure mapMeshFailure(" "\n} // namespace" failure_map.inc)
extract_discovery("${ACTION_SINK}" "ui::UiActionResult RuntimeChatActionSink::sendMessage(" "ui::UiActionResult RuntimeChatActionSink::markRead(" send_action.inc)
find_package(OpenSSL REQUIRED)
add_executable(discovery_probe discovery_probe.cpp
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_destination_registry.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_path_manager.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_transport_runtime.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/path_request_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp")
target_compile_definitions(discovery_probe PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_link_libraries(discovery_probe PRIVATE OpenSSL::Crypto)
add_executable(compose_retry compose_retry.cpp
    "${REPO}/modules/chat_presentation_adapters/src/chat_conversation_mapper.cpp")
foreach(target IN ITEMS discovery_probe compose_retry)
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
        "${REPO}/platform/esp/arduino_common/include"
        "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include"
        "${REPO}/modules/ui_presentation/include" "${REPO}/modules/chat_presentation_adapters/include")
    target_compile_options(${target} PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    add_test(NAME ${target} COMMAND ${target})
endforeach()
