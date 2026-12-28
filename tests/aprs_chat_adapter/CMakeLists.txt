cmake_minimum_required(VERSION 3.20)
project(aprs_chat_adapter LANGUAGES CXX)
enable_testing()
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
add_executable(aprs_chat_adapter test_chat_adapter.cpp
    "${ROOT}/modules/ui_aprs_runtime/src/chat_adapter.cpp"
    "${ROOT}/modules/chat_presentation_adapters/src/chat_conversation_mapper.cpp"
    "${ROOT}/modules/ui_presentation/src/chat/chat_workspace_model.cpp")
target_compile_features(aprs_chat_adapter PRIVATE cxx_std_20)
target_compile_definitions(aprs_chat_adapter PRIVATE TRAIL_MATE_LINUX_APRS=1)
target_include_directories(aprs_chat_adapter PRIVATE
    "${ROOT}/modules/core_aprs/include"
    "${ROOT}/modules/ui_aprs_runtime/include" "${ROOT}/modules/radio_aprs_contracts/include"
    "${ROOT}/modules/ui_presentation/include" "${ROOT}/modules/core_sys/include"
    "${ROOT}/modules/chat_presentation_adapters/include" "${ROOT}/modules/core_chat/include"
    "${ROOT}/third_party/aprs_weave/include")
if(MSVC)
    target_compile_options(aprs_chat_adapter PRIVATE /UNDEBUG)
else()
    target_compile_options(aprs_chat_adapter PRIVATE -UNDEBUG -Wall -Wextra -Werror)
endif()
add_test(NAME aprs_chat_adapter COMMAND aprs_chat_adapter)
