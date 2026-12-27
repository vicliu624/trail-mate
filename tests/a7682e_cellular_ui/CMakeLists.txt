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
add_executable(cellular_ui_term test_cellular_ui.cpp ${CELLULAR_PAGES})
target_compile_definitions(cellular_ui_term PRIVATE TRAIL_MATE_THEME_TEST=1 TRAIL_MATE_LAYOUT_TEST=1)
foreach(target launcher_ui launcher_ui_term launcher_ui_grid)
    add_executable(${target} test_launcher_ui.cpp
        "${REPO}/modules/ui_shared/src/ui/tdeck_pro/text_shell.cpp")
    target_compile_definitions(${target} PRIVATE TRAIL_MATE_TDECK_PRO_A7682E=1)
endforeach()
target_compile_definitions(launcher_ui_term PRIVATE TRAIL_MATE_THEME_TEST=1 TRAIL_MATE_LAYOUT_TEST=1)
target_compile_definitions(launcher_ui_grid PRIVATE TRAIL_MATE_LAYOUT_TEST=1)

enable_testing()
foreach(target cellular_ui cellular_ui_term launcher_ui launcher_ui_term launcher_ui_grid)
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

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Keep real page construction and lifetime paths, discarding unused services.
    add_executable(mono_page_lifetime test_page_lifetime.cpp)
    add_executable(mono_layout test_mono_layout.cpp stubs/ui_runtime.cpp
        "${REPO}/modules/ui_mono/src/screens/screen_240x320/screen_app.cpp"
        "${REPO}/modules/ui_shared/src/ui/components/bottom_bar.cpp")
    target_compile_definitions(mono_layout PRIVATE TRAIL_MATE_LAYOUT_TEST=1)
    target_include_directories(mono_layout PRIVATE stubs)
    # GCC 13 ICEs in gimple_add_tmp_var on the second ScreenState{} assignment.
    target_compile_options(mono_layout PRIVATE
        "$<$<AND:$<COMPILE_LANG_AND_ID:CXX,GNU>,$<VERSION_LESS:$<CXX_COMPILER_VERSION>,14>>:-fno-elide-constructors>")
    file(GLOB modules LIST_DIRECTORIES true "${REPO}/modules/*/include")
    foreach(target mono_page_lifetime mono_layout)
        target_sources(${target} PRIVATE
            "${REPO}/modules/ui_shared/src/ui/tdeck_pro/font/tdeck_pro_unifont_16.c"
            "${REPO}/modules/ui_shared/src/ui/tdeck_pro/text_font.cpp")
        target_compile_features(${target} PRIVATE cxx_std_17)
        target_compile_definitions(${target} PRIVATE ARDUINO_T_DECK_PRO=1
            TRAIL_MATE_TDECK_PRO_A7682E=1 TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
        target_compile_options(${target} PRIVATE -ffunction-sections -fdata-sections
            -fno-sanitize=vptr -UNDEBUG)
        target_link_options(${target} PRIVATE -Wl,--gc-sections)
        target_include_directories(${target} PRIVATE ${modules}
            "${REPO}/platform/shared/include" "${REPO}/modules/core_chat/generated"
            "${REPO}/modules/core_chat/third_party/nanopb"
            "${REPO}/modules/ui_mono/src/screens/screen_240x320")
        target_link_libraries(${target} PRIVATE lvgl)
        add_test(NAME ${target} COMMAND ${target})
    endforeach()
endif()
