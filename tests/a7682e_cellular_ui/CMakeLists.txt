cmake_minimum_required(VERSION 3.20)
project(a7682e_cellular_ui LANGUAGES C CXX)
get_filename_component(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
if(NOT TARGET lvgl)
    set(LVGL_DIR "${REPO}/.pio/libdeps/tdeck_pro_a7682e/lvgl" CACHE PATH "LVGL 9.4 source directory")
    set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h" CACHE FILEPATH "" FORCE)
    set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
    set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)
    add_subdirectory("${LVGL_DIR}" lvgl EXCLUDE_FROM_ALL)
endif()

file(GLOB CELLULAR_PAGES CONFIGURE_DEPENDS
    "${REPO}/modules/ui_mono/src/screens/screen_240x320/cellular*.cpp")
add_executable(cellular_ui test_cellular_ui.cpp ${CELLULAR_PAGES})
add_executable(launcher_ui test_launcher_ui.cpp
    "${REPO}/modules/ui_shared/src/ui/tdeck_pro/text_shell.cpp")
target_compile_definitions(launcher_ui PRIVATE TRAIL_MATE_TDECK_PRO_A7682E=1)

enable_testing()
foreach(target cellular_ui launcher_ui)
    target_sources(${target} PRIVATE
        stubs/ui_runtime.cpp
        "${REPO}/modules/ui_shared/src/ui/components/bottom_bar.cpp"
        "${REPO}/modules/ui_shared/src/ui/tdeck_pro/font/tdeck_pro_unifont_16.c"
        "${REPO}/modules/ui_shared/src/ui/tdeck_pro/text_font.cpp")
    target_compile_definitions(${target} PRIVATE ARDUINO_T_DECK_PRO=1)
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_include_directories(${target} PRIVATE
        stubs
        "${REPO}/modules/ui_shared/include"
        "${REPO}/modules/ui_mono/include"
        "${REPO}/modules/core_sys/include")
    target_link_libraries(${target} PRIVATE lvgl)
    add_test(NAME ${target} COMMAND ${target})
endforeach()
