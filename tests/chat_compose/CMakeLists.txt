cmake_minimum_required(VERSION 3.20)
project(chat_compose_contract LANGUAGES C CXX)
enable_testing()
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(LVGL_DIR "" CACHE PATH "Firmware LVGL 9.4 source")
set(LVGL_LIBRARY "" CACHE FILEPATH "Optional LVGL built with contacts_card_view/lv_conf.h")
set(LV_BUILD_CONF_PATH "${REPO}/tests/contacts_card_view/lv_conf.h" CACHE PATH "" FORCE)
if(NOT LVGL_LIBRARY)
    set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
    set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    add_subdirectory("${LVGL_DIR}" lvgl)
    set(LVGL_LIBRARY lvgl)
endif()
set(UI "${REPO}/modules/ui_shared")
set(UX "${REPO}/modules/ui_lvgl_ux_packs")
set(CHAT "${UI}/src/ui/screens/chat")
set(CONTROLLER "${CHAT}/chat_ui_controller.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CONTROLLER}")
file(READ "${CONTROLLER}" SOURCE)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/compose_owner.inc" "")
foreach(METHOD cleanupComposeIme prepareComposeScreen)
    string(FIND "${SOURCE}" "void UiController::${METHOD}(" START)
    if(START LESS 0)
        message(FATAL_ERROR "Missing compose ownership method: ${METHOD}")
    endif()
    string(SUBSTRING "${SOURCE}" ${START} -1 TAIL)
    string(FIND "${TAIL}" "\n}" END)
    math(EXPR LENGTH "${END} + 2")
    string(SUBSTRING "${TAIL}" 0 ${LENGTH} BODY)
    file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/compose_owner.inc" "${BODY}\n")
endforeach()
set(COMPOSE_CONTRACT_SOURCES test_compose.cpp
    ${UI}/tests/support/ui_feedback_capture.cpp
    ${CHAT}/chat_compose_components.cpp ${CHAT}/chat_compose_input.cpp
    ${CHAT}/chat_compose_layout.cpp ${CHAT}/chat_compose_styles.cpp ${CHAT}/chat_conversation_layout.cpp
    ${UI}/src/ui/widgets/text_candidate_picker.cpp ${UI}/src/ui/widgets/text_candidate_data.cpp
    ${UI}/src/ui/widgets/top_bar.cpp ${UI}/src/ui/page/page_profile.cpp
    ${UI}/src/ui/widgets/ime/ime_widget.cpp ${UI}/src/ui/widgets/ime/pinyin_ime.cpp
    ${UI}/src/ui/widgets/ime/ime_input_mode_descriptor.cpp
    ${UX}/tests/touch_editor/test_support.cpp
    ${UX}/src/common/touch_text_editor.cpp ${UX}/src/common/input_layout.cpp)
function(add_compose_test target)
    add_executable(${target} ${COMPOSE_CONTRACT_SOURCES})
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
        ${UI}/tests/geocaching/stubs ${UX}/tests/touch_editor/stubs ${UI}/tests/support
        ${REPO}/modules/ui_lvgl_core/include ${UI}/include ${UX}/include ${REPO}/modules/core_chat/include ${REPO}/modules/core_sys/include
        ${REPO}/modules/ui_presentation/include ${REPO}/modules/core_team/include
        ${REPO}/tests/contacts_card_view ${LVGL_DIR} ${REPO}/platform/linux/common/include)
    target_compile_definitions(${target} PRIVATE LV_CONF_INCLUDE_SIMPLE UI_SHARED_TOUCH_IME_ENABLED=1 TRAIL_MATE_LAYOUT_TEST=1)
    target_compile_options(${target} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/UNDEBUG,-UNDEBUG>)
    target_link_libraries(${target} PRIVATE ${LVGL_LIBRARY})
    add_test(NAME ${target} COMMAND ${target})
endfunction()
add_compose_test(chat_compose_contract)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Exercise the actual physical softkey placement and bindings. Discard
    # unrelated keyboard handlers for other apps in this standalone test.
    add_library(compose_softkeys OBJECT ${UI}/src/ui/input/cardputer_keyboard.cpp)
    target_compile_features(compose_softkeys PRIVATE cxx_std_20)
    target_compile_definitions(compose_softkeys PRIVATE LV_CONF_INCLUDE_SIMPLE TRAIL_MATE_CARDPUTER_ZERO_LINUX=1
        TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
    target_compile_options(compose_softkeys PRIVATE -ffunction-sections -fdata-sections)
    target_include_directories(compose_softkeys PRIVATE ${REPO}/tests/contacts_card_view ${LVGL_DIR}
        ${UI}/include ${REPO}/modules/ui_presentation/include ${REPO}/modules/core_chat/include
        ${REPO}/modules/core_sys/include ${REPO}/modules/core_music/include
        ${REPO}/modules/core_gps/include ${REPO}/platform/linux/common/include)
    add_compose_test(zero_chat_compose_contract)
    target_compile_definitions(zero_chat_compose_contract PRIVATE TRAIL_MATE_CARDPUTER_ZERO_LINUX=1)
    target_link_libraries(zero_chat_compose_contract PRIVATE compose_softkeys)
    target_link_options(zero_chat_compose_contract PRIVATE -Wl,--gc-sections)
endif()

add_executable(watch_chat_contract test_watch.cpp ${UX}/tests/touch_editor/test_support.cpp
    ${REPO}/modules/chat_presentation_adapters/src/chat_conversation_mapper.cpp)
target_compile_features(watch_chat_contract PRIVATE cxx_std_17)
target_include_directories(watch_chat_contract PRIVATE watch_fakes
    ${REPO}/modules/chat_presentation_adapters/include ${REPO}/modules/core_team/include
    ${UI}/src/ui/screens/chat_watch ${UI}/include ${REPO}/modules/ui_presentation/include
    ${REPO}/modules/core_chat/include ${REPO}/modules/core_sys/include
    ${REPO}/tests/contacts_card_view ${LVGL_DIR} ${REPO}/platform/linux/common/include)
target_compile_definitions(watch_chat_contract PRIVATE LV_CONF_INCLUDE_SIMPLE ARDUINO_T_WATCH_S3 TRAIL_MATE_LAYOUT_TEST=1
    TRAIL_MATE_WATCH_MORSE_PDM_SCK=1 TRAIL_MATE_WATCH_MORSE_PDM_DATA=2)
target_compile_options(watch_chat_contract PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/UNDEBUG,-UNDEBUG>)
target_link_libraries(watch_chat_contract PRIVATE ${LVGL_LIBRARY})
add_test(NAME watch_chat_contract COMMAND watch_chat_contract)

add_executable(chat_sender_contract test_sender.cpp)
target_compile_features(chat_sender_contract PRIVATE cxx_std_17)
target_include_directories(chat_sender_contract PRIVATE
    ${REPO}/modules/core_gps/include
    ${UI}/include ${REPO}/modules/ui_presentation/include
    ${REPO}/modules/core_chat/include ${REPO}/modules/core_sys/include
    ${REPO}/modules/core_chat/generated ${REPO}/modules/core_chat/third_party/nanopb)
target_compile_definitions(chat_sender_contract PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
target_compile_options(chat_sender_contract PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/UNDEBUG,-UNDEBUG>)
add_test(NAME chat_sender_contract COMMAND chat_sender_contract)
