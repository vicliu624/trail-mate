cmake_minimum_required(VERSION 3.20)
project(GeocachingPageTests LANGUAGES C CXX)
enable_testing()
get_filename_component(REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)
set(LVGL_SOURCE_DIR "${REPO_ROOT}/.pio/libdeps/tlora_pager_lr1121/lvgl" CACHE PATH "Firmware LVGL source")
file(GLOB_RECURSE LVGL_SOURCES CONFIGURE_DEPENDS "${LVGL_SOURCE_DIR}/src/*.c")
add_library(page_test_lvgl STATIC ${LVGL_SOURCES})
target_include_directories(page_test_lvgl PUBLIC "${LVGL_SOURCE_DIR}")
target_compile_definitions(page_test_lvgl PUBLIC LV_CONF_SKIP=1 LV_USE_STDLIB_MALLOC=0
    LV_MEM_SIZE=1048576 LV_USE_STDLIB_STRING=1 LV_USE_STDLIB_SPRINTF=1
    LV_USE_SNAPSHOT=1 LV_FONT_MONTSERRAT_12=1 LV_FONT_MONTSERRAT_16=1 LV_FONT_MONTSERRAT_20=1)
add_executable(geocaching_page_test test_page.cpp
    "${REPO_ROOT}/third_party/yxml/yxml.c"
    "${REPO_ROOT}/modules/ui_lvgl_ux_packs/tests/touch_editor/test_support.cpp"
    "${REPO_ROOT}/modules/ui_lvgl_ux_packs/src/common/touch_text_editor.cpp"
    "${REPO_ROOT}/modules/ui_lvgl_ux_packs/src/common/input_layout.cpp"
    "${REPO_ROOT}/modules/ui_shared/src/ui/widgets/ime/ime_widget.cpp"
    "${REPO_ROOT}/modules/ui_shared/src/ui/widgets/ime/pinyin_ime.cpp"
    "${REPO_ROOT}/modules/ui_shared/src/ui/widgets/ime/ime_input_mode_descriptor.cpp"
    "${REPO_ROOT}/modules/ui_shared/src/ui/screens/geocaching/geocaching_page_shell.cpp"
    "${REPO_ROOT}/modules/ui_shared/src/ui/components/widget_styles.cpp"
    "${REPO_ROOT}/modules/ui_shared/src/ui/widgets/top_bar.cpp"
    "${REPO_ROOT}/modules/ui_shared/src/ui/page/page_profile.cpp")
target_include_directories(geocaching_page_test PRIVATE stubs
    "${REPO_ROOT}/modules/core_sys/include"
    "${REPO_ROOT}/modules/core_gps/include"
    "${REPO_ROOT}/modules/core_track_sharing/include"
    "${REPO_ROOT}/third_party/yxml"
    "${REPO_ROOT}/modules/ui_lvgl_ux_packs/tests/touch_editor/stubs"
    "${REPO_ROOT}/modules/ui_lvgl_ux_packs/include"
    "${REPO_ROOT}/modules/ui_shared/include" "${REPO_ROOT}/modules/ui_presentation/include")
target_compile_features(geocaching_page_test PRIVATE cxx_std_17)
target_compile_definitions(geocaching_page_test PRIVATE UI_SHARED_TOUCH_IME_ENABLED=1)
target_link_libraries(geocaching_page_test PRIVATE page_test_lvgl)
if(MSVC)
    target_compile_options(geocaching_page_test PRIVATE /utf-8)
endif()
add_test(NAME geocaching_page_480 COMMAND geocaching_page_test 480 222 "${CMAKE_CURRENT_BINARY_DIR}/pager")
add_test(NAME geocaching_page_320 COMMAND geocaching_page_test 320 240 "${CMAKE_CURRENT_BINARY_DIR}/tdeck")
add_test(NAME geocaching_page_240 COMMAND geocaching_page_test 240 320 "${CMAKE_CURRENT_BINARY_DIR}/l2")

option(TRAIL_MATE_THEME_PREVIEW "Capture native and Term LVGL page renders with GNU ld" OFF)
if(TRAIL_MATE_THEME_PREVIEW)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    target_sources(geocaching_page_test PRIVATE "${REPO_ROOT}/tests/theme/test_renderer.cpp")
    target_compile_options(geocaching_page_test PRIVATE -UNDEBUG)
    foreach(kind rect label line arc)
        target_link_options(geocaching_page_test PRIVATE "-Wl,--wrap=lv_obj_init_draw_${kind}_dsc")
    endforeach()
    add_test(NAME theme_previews
        COMMAND "${Python3_EXECUTABLE}" -B "${REPO_ROOT}/tests/theme/check_renderer.py"
        "$<TARGET_FILE:geocaching_page_test>" "${CMAKE_CURRENT_BINARY_DIR}/previews")
endif()
