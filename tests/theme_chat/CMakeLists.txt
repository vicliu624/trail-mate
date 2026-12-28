cmake_minimum_required(VERSION 3.20)
project(theme_conversation LANGUAGES C CXX)
enable_testing()
get_filename_component(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(LVGL_DIR "" CACHE PATH "LVGL 9.4 source")
set(LVGL_LIBRARY "" CACHE FILEPATH "Optional LVGL built with contacts_card_view/lv_conf.h")
if(NOT LVGL_LIBRARY)
    set(LV_BUILD_CONF_PATH "${REPO}/tests/contacts_card_view/lv_conf.h" CACHE PATH "" FORCE)
    set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
    set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    add_subdirectory("${LVGL_DIR}" lvgl)
    set(LVGL_LIBRARY lvgl)
endif()
set(CHAT "${REPO}/modules/ui_shared/src/ui/screens/chat")
set(THEME_CONVERSATION_SOURCES test_conversation.cpp services.cpp
    ${CHAT}/chat_conversation_components.cpp ${CHAT}/chat_conversation_styles.cpp
    ${CHAT}/chat_conversation_layout.cpp ${REPO}/modules/ui_shared/src/ui/page/page_profile.cpp
    ${REPO}/modules/ui_lvgl_ux_packs/tests/touch_editor/test_support.cpp)
foreach(target IN ITEMS theme_conversation theme_conversation_aprs)
    add_executable(${target} ${THEME_CONVERSATION_SOURCES})
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_include_directories(${target} PRIVATE fakes ${REPO}/tests/contacts_card_view ${LVGL_DIR}
        ${REPO}/modules/ui_shared/include ${REPO}/modules/ui_presentation/include
        ${REPO}/modules/ui_lvgl_core/include ${REPO}/modules/ui_lvgl_ux_packs/include
        ${REPO}/modules/core_sys/include ${REPO}/modules/core_chat/include ${REPO}/platform/linux/common/include)
    target_compile_definitions(${target} PRIVATE LV_CONF_INCLUDE_SIMPLE TRAIL_MATE_DESIGN_TEST=1 TRAIL_MATE_THEME_TEST=1)
    target_compile_options(${target} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/UNDEBUG,-UNDEBUG>)
    target_link_libraries(${target} PRIVATE ${LVGL_LIBRARY})
    add_test(NAME ${target} COMMAND ${target})
endforeach()
target_compile_definitions(theme_conversation_aprs PRIVATE TRAIL_MATE_LINUX_APRS=1)
