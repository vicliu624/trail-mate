cmake_minimum_required(VERSION 3.20)
project(TrailMateToolLayouts LANGUAGES C CXX)
enable_testing()
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(PREVIEW "${ROOT}/tools/web_simulator")

# Reuse the simulator's page catalogue, model adapters, LVGL and board flags
# with native display/input dispatch. No SD, network or board access.
set(EMSCRIPTEN ON)
add_subdirectory("${PREVIEW}" simulator EXCLUDE_FROM_ALL)
get_target_property(SOURCES trailmate_tdeck SOURCES)
list(FILTER SOURCES EXCLUDE REGEX "(/gps_page_runtime|/energy_sweep_page_runtime|/wireless_companion_runtime)[.]cpp$")
set_target_properties(trailmate_tdeck PROPERTIES
    SOURCES "${SOURCES}"
    COMPILE_OPTIONS "-O0;-UNDEBUG;-ffunction-sections;-fdata-sections"
    LINK_OPTIONS "-Wl,--gc-sections"
    SUFFIX "" OUTPUT_NAME "tool_layouts"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
target_include_directories(trailmate_tdeck PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(trailmate_tdeck PRIVATE TRAIL_MATE_LAYOUT_TEST=1)
target_sources(trailmate_tdeck PRIVATE test_tools.cpp test_route.cpp test_probe.cpp host_services.cpp)
set_source_files_properties(test_probe.cpp TARGET_DIRECTORY trailmate_tdeck PROPERTIES COMPILE_DEFINITIONS "ARDUINO=10819")
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
target_sources(trailmate_tdeck PRIVATE "${ROOT}/tests/theme/test_renderer.cpp")
set_property(SOURCE
    "${ROOT}/modules/ui_shared/src/ui/screens/gnss/gnss_skyplot_page_runtime.cpp"
    "${ROOT}/modules/ui_shared/src/ui/screens/walkie_talkie/walkie_talkie_page_runtime.cpp"
    "${ROOT}/tests/theme/test_renderer.cpp" test_tools.cpp
    TARGET_DIRECTORY trailmate_tdeck APPEND PROPERTY COMPILE_DEFINITIONS TRAIL_MATE_THEME_TEST=1)
foreach(kind IN ITEMS rect label line arc)
    target_link_options(trailmate_tdeck PRIVATE "-Wl,--wrap=lv_obj_init_draw_${kind}_dsc")
endforeach()
add_custom_target(check_tool_layouts ALL DEPENDS trailmate_tdeck)
foreach(board IN ITEMS deck pager)
    if(board STREQUAL "deck")
        set(profile tdeck_full)
    else()
        set(profile pager_compact_sx1262)
    endif()
    set(theme "${CMAKE_CURRENT_BINARY_DIR}/${profile}/trailmate.term/theme.tmb")
    add_custom_command(OUTPUT "${theme}"
        COMMAND "${Python3_EXECUTABLE}" -B "${ROOT}/scripts/theme_profiles.py"
            --profile "${profile}" --out "${CMAKE_CURRENT_BINARY_DIR}"
        DEPENDS "${ROOT}/scripts/theme_profiles.py" "${ROOT}/scripts/theme_layout.py"
            "${ROOT}/themes/layouts/routes.json"
            "${ROOT}/themes/factory/builtin.default/profiles/${profile}/theme.json"
            "${ROOT}/themes/official/trailmate.term/profiles/${profile}/theme.json"
        VERBATIM)
    add_custom_target(tool_palette_${board} DEPENDS "${theme}")
    add_dependencies(trailmate_tdeck tool_palette_${board})
    foreach(mode IN ITEMS native forward0 forward8 reverse0 reverse8)
        add_test(NAME tool_layout_${board}_${mode} COMMAND trailmate_tdeck ${board} ${mode})
        if(NOT mode STREQUAL "native")
            set_tests_properties(tool_layout_${board}_${mode} PROPERTIES ENVIRONMENT "TM_TEST_THEME=${theme}")
        endif()
    endforeach()
endforeach()
