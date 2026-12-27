cmake_minimum_required(VERSION 3.20)
project(TrailMateThemeShell LANGUAGES C CXX)
include(CTest)

set(LVGL_SOURCE_DIR "" CACHE PATH "LVGL 9.4 source directory")
if(NOT EXISTS "${LVGL_SOURCE_DIR}/lvgl.h")
    message(FATAL_ERROR "Use the LVGL 9.4 dependency installed by PlatformIO")
endif()
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(shared "${root}/modules/ui_shared/src/ui")
set(ux "${root}/modules/ui_lvgl_ux_packs")
file(GLOB_RECURSE lvgl_sources CONFIGURE_DEPENDS "${LVGL_SOURCE_DIR}/src/*.c")
add_library(shell_lvgl STATIC ${lvgl_sources})
target_include_directories(shell_lvgl PUBLIC "${LVGL_SOURCE_DIR}")
target_compile_definitions(shell_lvgl PUBLIC
    LV_CONF_SKIP=1 LV_USE_STDLIB_MALLOC=1 LV_USE_STDLIB_STRING=1
    LV_USE_STDLIB_SPRINTF=1 LV_FONT_MONTSERRAT_12=1 LV_FONT_MONTSERRAT_16=1
    LV_FONT_MONTSERRAT_18=1 LV_FONT_MONTSERRAT_20=1 LV_FONT_MONTSERRAT_24=1
    LV_FONT_MONTSERRAT_36=1 LV_FONT_MONTSERRAT_48=1)
if(UNIX)
    target_link_libraries(shell_lvgl PUBLIC m)
endif()

add_executable(test_shell test_shell.cpp
    "${shared}/ui_boot.cpp" "${shared}/watch_face.cpp"
    "${shared}/components/screen_saver_overlay.cpp"
    "${shared}/widgets/ble_pairing_popup.cpp" "${shared}/widgets/system_notification.cpp"
    "${shared}/widgets/busy_overlay.cpp" "${shared}/widgets/foreground_operation_overlay.cpp"
    "${shared}/widgets/progress_overlay_presenter.cpp" "${shared}/widgets/text_candidate_picker.cpp"
    "${shared}/widgets/text_candidate_data.cpp" "${shared}/widgets/ime/ime_widget.cpp"
    "${shared}/widgets/ime/pinyin_ime.cpp" "${shared}/widgets/ime/ime_input_mode_descriptor.cpp"
    "${shared}/page/page_profile.cpp" "${ux}/tests/touch_editor/test_support.cpp"
    "${ux}/src/common/touch_text_editor.cpp" "${ux}/src/common/input_layout.cpp"
    "${ux}/src/packs/deck_touch_ux_pack.cpp" "${ux}/src/ux/screen_registry.cpp"
    "${ux}/src/ux/input_binding_set.cpp" "${root}/modules/ui_presentation/src/page/page_manifest.cpp")
target_compile_features(test_shell PRIVATE cxx_std_17)
target_compile_definitions(test_shell PRIVATE ARDUINO_T_WATCH_S3=1
    UI_SHARED_TOUCH_IME_ENABLED=1 TRAIL_MATE_LAYOUT_TEST=1)
target_include_directories(test_shell PRIVATE
    "${shared}" "${root}/modules/ui_shared/include" "${root}/modules/core_sys/include"
    "${ux}/include" "${root}/modules/ui_presentation/include"
    "${root}/modules/ui_lvgl_core/include" "${root}/platform/linux/common/include"
    "${ux}/tests/touch_editor/stubs")
if(MSVC)
    target_compile_options(test_shell PRIVATE /utf-8 /UNDEBUG)
else()
    target_compile_options(test_shell PRIVATE -UNDEBUG)
endif()
target_link_libraries(test_shell PRIVATE shell_lvgl)

foreach(mode native forward reverse)
    add_test(NAME shell_${mode} COMMAND test_shell ${mode})
endforeach()
