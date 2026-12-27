cmake_minimum_required(VERSION 3.20)
project(TrailMateColorParity LANGUAGES C CXX)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(PREVIEW "${ROOT}/tools/web_simulator")
set(RUNTIME "${ROOT}/platform/esp/arduino_common/src/ui/runtime")
set(PARITY_MEDIA "" CACHE PATH "Directory with the signed pins and media for each profile")
set(EMSCRIPTEN ON)
set(TRAIL_MATE_PREVIEW_P4 ON CACHE BOOL "")
add_subdirectory("${PREVIEW}" simulator EXCLUDE_FROM_ALL)

function(board_target target board)
    get_target_property(sources trailmate_tdeck SOURCES)
    add_executable(${target})
    foreach(input IN LISTS sources)
        if(NOT IS_ABSOLUTE "${input}")
            set(input "${PREVIEW}/${input}")
        endif()
        get_source_file_property(flags "${input}" TARGET_DIRECTORY trailmate_tdeck COMPILE_DEFINITIONS)
        if(flags)
            set_source_files_properties("${input}" PROPERTIES COMPILE_DEFINITIONS "${flags}")
        endif()
        target_sources(${target} PRIVATE "${input}")
    endforeach()
    get_target_property(headers trailmate_tdeck INCLUDE_DIRECTORIES)
    target_include_directories(${target} PRIVATE ${headers})
    target_compile_definitions(${target} PRIVATE LV_CONF_INCLUDE_SIMPLE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22 ${board}=1)
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_link_libraries(${target} PRIVATE tmap::tmap lvgl)
endfunction()

# Reuse each simulator's complete set of page sources and board definitions.
# Watch and Tab5 use the same source catalogue, with their own board macros.
function(parity target profile)
    get_target_property(sources ${target} SOURCES)
    list(FILTER sources EXCLUDE REGEX "(^|/)(native_runtime|native_chat|wireless_companion_runtime)[.]cpp$")
    # Drive the real internal renderers without exposing test APIs to the device.
    foreach(page settings_page_components contacts_page_components team_page_components
                 tracker_page_components gps_page_runtime energy_sweep_page_runtime geocaching_page_shell
                 extensions_page_runtime network_page_shell usb_page_runtime
                 walkie_talkie_page_runtime sstv_page_runtime)
        list(FILTER sources EXCLUDE REGEX "/${page}[.]cpp$")
        list(APPEND sources "${CMAKE_CURRENT_LIST_DIR}/${page}.cpp")
    endforeach()
    set_target_properties(${target} PROPERTIES
        SOURCES "${sources}"
        COMPILE_OPTIONS "-O0;-UNDEBUG;-ffunction-sections;-fdata-sections"
        LINK_OPTIONS "-Wl,--gc-sections"
        SUFFIX "" OUTPUT_NAME "${profile}"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
    target_sources(${target} PRIVATE capture.cpp storage.cpp conversation.cpp
        "${ROOT}/tests/theme_tools/host_services.cpp" "${RUNTIME}/theme_runtime.cpp")
    if(profile STREQUAL "tdeck_full" OR profile MATCHES "^pager_compact_")
        target_sources(${target} PRIVATE agenda_fixture.cpp)
        # Track filenames contain the Linux PID. Only the recording fixture
        # substitutes that component while writing to its own temporary SD.
        target_link_options(${target} PRIVATE "-Wl,--wrap=getpid")
    endif()
    if(NOT profile STREQUAL "twatch_compact")
        set(ui "${ROOT}/modules/ui_shared/src/ui")
        target_sources(${target} PRIVATE system_fixture.cpp fixed_fixture.cpp
            "${ui}/ui_boot.cpp" "${ui}/components/screen_saver_overlay.cpp"
            "${ui}/widgets/ble_pairing_popup.cpp" "${ui}/widgets/reticulum_call_overlay.cpp"
            "${ui}/widgets/toast/toast_widget.cpp" "${ui}/widgets/progress_overlay_presenter.cpp")
    endif()
    target_include_directories(${target} PRIVATE "${PARITY_MEDIA}/${profile}" "${PREVIEW}"
        "${RUNTIME}" "${ROOT}/platform/esp/idf_common/include"
        "${ROOT}/tests/theme_integration" "${ROOT}/tests/theme_tools")
    target_compile_definitions(${target} PRIVATE TRAIL_MATE_THEME_RUNTIME=1)
    set_source_files_properties(energy_sweep_page_runtime.cpp walkie_talkie_page_runtime.cpp
        sstv_page_runtime.cpp usb_page_runtime.cpp TARGET_DIRECTORY ${target}
        PROPERTIES COMPILE_DEFINITIONS "ARDUINO=10819")
    target_link_libraries(${target} PRIVATE mbedcrypto png)
    target_link_options(${target} PRIVATE "-Wl,--wrap=_ZN2ui4skin6layoutENS0_5RouteE")
    foreach(name open fopen time lv_image_set_src lv_obj_init_draw_rect_dsc lv_obj_init_draw_label_dsc
                 lv_obj_init_draw_arc_dsc lv_obj_init_draw_line_dsc)
        target_link_options(${target} PRIVATE "-Wl,--wrap=${name}")
    endforeach()
    add_custom_target(${profile}_proof DEPENDS ${target})
endfunction()

board_target(parity_watch ARDUINO_T_WATCH_S3)
file(GLOB watch_views "${ROOT}/modules/ui_shared/src/ui/screens/chat_watch/*.cpp")
target_sources(parity_watch PRIVATE ${watch_views})
target_include_directories(parity_watch BEFORE PRIVATE "${ROOT}/tests/chat_compose/watch_fakes")
target_compile_definitions(parity_watch PRIVATE TRAIL_MATE_WATCH_MORSE_PDM_SCK=1 TRAIL_MATE_WATCH_MORSE_PDM_DATA=2)
board_target(parity_tab5 TRAIL_MATE_ESP_BOARD_TAB5)
board_target(parity_lr1121 ARDUINO_T_LORA_PAGER)
target_compile_definitions(parity_lr1121 PRIVATE ARDUINO_LILYGO_LORA_LR1121=1)
parity(parity_watch twatch_compact)
parity(parity_tab5 tab5_touch)
parity(parity_lr1121 pager_compact_lr1121)
parity(trailmate_tdeck tdeck_full)
parity(trailmate_pager pager_compact_sx1262)
parity(trailmate_p4_tft p4_tft_touch)
parity(trailmate_p4_amoled p4_amoled_touch)
