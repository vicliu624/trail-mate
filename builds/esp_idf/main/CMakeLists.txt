include("${CMAKE_CURRENT_LIST_DIR}/../ESP_IDF_COMPONENT_SOURCES.cmake")

# GCC 14's O2 inlining cannot prove std::sort's bounded 8-entry range here.
# Keep the diagnostic, but do not make this specific false positive fatal on P4.
if(TRAIL_MATE_IDF_TARGET MATCHES "^t_display_p4_(tft|amoled)(_lr2021)?$")
    set_source_files_properties(
        "${TRAILMATE_ROOT}/modules/core_chat/src/delivery/chat_message_ledger.cpp"
        PROPERTIES COMPILE_OPTIONS "-Wno-error=array-bounds")
    # copyHost() writes an explicit NUL after its bounded strncpy call.
    set_source_files_properties(
        "${TRAILMATE_ROOT}/platform/esp/arduino_common/src/chat/infra/reticulum/reticulum_interfaces.cpp"
        PROPERTIES COMPILE_OPTIONS "-Wno-error=stringop-truncation")
    # Every msgpack append checks `used` against the caller's 96-byte capacity.
    set_source_files_properties(
        "${TRAILMATE_ROOT}/platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp"
        PROPERTIES COMPILE_OPTIONS "-Wno-error=array-bounds")
endif()

set(TRAILMATE_ESP_IDF_PLATFORM_SOURCES
    ${TRAILMATE_ESP_IDF_PLATFORM_COMMON_SOURCES})

set(TRAILMATE_ESP_IDF_UI_SOURCES
    ${TRAILMATE_ESP_IDF_UI_SHARED_SOURCES})

if(TRAIL_MATE_IDF_TARGET STREQUAL "tdeck")
    list(APPEND TRAILMATE_ESP_IDF_UI_SOURCES
        ${TRAILMATE_ESP_IDF_TDECK_PRO_UI_SOURCES}
        ${TRAILMATE_ESP_IDF_MONO_240X320_UI_SOURCES})
endif()

if(TRAIL_MATE_IDF_TARGET STREQUAL "tab5")
    list(APPEND TRAILMATE_ESP_IDF_PLATFORM_SOURCES
        ${TRAILMATE_ESP_IDF_TAB5_BOARD_SOURCES})
elseif(TRAIL_MATE_IDF_TARGET MATCHES "^t_display_p4_(tft|amoled)(_lr2021)?$")
    list(APPEND TRAILMATE_ESP_IDF_PLATFORM_SOURCES
        ${TRAILMATE_ESP_IDF_T_DISPLAY_P4_BOARD_SOURCES})
endif()

if(TRAIL_MATE_IDF_TARGET MATCHES "_lr2021$")
    list(APPEND TRAILMATE_ESP_IDF_PLATFORM_SOURCES
        "${TRAILMATE_ROOT}/platform/esp/idf_common/src/lr2021_radio.cpp"
        "${TRAILMATE_ROOT}/platform/esp/idf_common/src/platform_ui_fm_runtime.cpp"
        "${TRAILMATE_ROOT}/platform/esp/idf_common/src/platform_ui_radio_iq_runtime.cpp")
endif()

# ESP-IDF 6 moved cJSON out of the built-in json component. The component
# manifest supplies espressif/cjson there; IDF 5 retains its built-in provider.
set(TRAILMATE_ESP_IDF_JSON_REQUIRES)
if(IDF_VERSION_MAJOR LESS 6)
    list(APPEND TRAILMATE_ESP_IDF_JSON_REQUIRES json)
endif()

idf_component_register(
    SRCS
        "idf_entry.cpp"
        ${TRAILMATE_ESP_IDF_APP_SHELL_SOURCES}
        ${TRAILMATE_ESP_IDF_PRODUCT_COMPOSITION_SOURCES}
        ${TRAILMATE_ESP_IDF_CORE_HOSTLINK_SOURCES}
        ${TRAILMATE_ESP_IDF_CORE_SYS_SOURCES}
        ${TRAILMATE_ESP_IDF_CORE_MUSIC_SOURCES}
        ${TRAILMATE_ESP_IDF_CORE_SSTV_SOURCES}
        ${TRAILMATE_ESP_IDF_CORE_WALKIE_SOURCES}
        ${TRAILMATE_ESP_IDF_AGENDA_WIDGET_SOURCES}
        ${TRAILMATE_ESP_IDF_CORE_DEVICE_SOURCES}
        ${TRAILMATE_ESP_IDF_CORE_GPS_SOURCES}
        ${TRAILMATE_ESP_IDF_CORE_CHAT_SOURCES}
        ${TRAILMATE_ESP_IDF_CORE_TEAM_SOURCES}
        ${TRAILMATE_ESP_IDF_CORE_MESH_SOURCES}
        ${TRAILMATE_ESP_IDF_CORE_PHONE_SOURCES}
        ${TRAILMATE_ESP_IDF_UI_SOURCES}
        ${TRAILMATE_ESP_IDF_UI_PRESENTATION_SOURCES}
        ${TRAILMATE_ESP_IDF_UI_LVGL_UX_PACK_SOURCES}
        ${TRAILMATE_ESP_IDF_PLATFORM_SOURCES}
    INCLUDE_DIRS
        ${TRAILMATE_ESP_IDF_FINAL_INCLUDE_DIRS}
    REQUIRES
        app_update
        driver
        esp_app_format
        esp_codec_dev
        esp_lcd
        esp_lvgl_port
        esp_serial_slave_link
        esp_tinyusb
        esp_timer
        espcoredump
        fatfs
        ${TRAILMATE_ESP_IDF_JSON_REQUIRES}
        m5stack_tab5
        mbedtls
        nvs_flash
        sensor_bmi270
        t_display_p4
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE
    TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22
    TRAIL_MATE_SDFAT_SDMMC=1
    SDFAT_FILE_TYPE=3
    USE_BLOCK_DEVICE_INTERFACE=1
    ENABLE_ARDUINO_FEATURES=0
    ENABLE_ARDUINO_SERIAL=0
    ENABLE_ARDUINO_STRING=0
    USE_FCNTL_H=1)

if(TRAIL_MATE_IDF_TARGET STREQUAL "tab5")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE TRAIL_MATE_ESP_BOARD_TAB5=1)
elseif(TRAIL_MATE_IDF_TARGET MATCHES "^t_display_p4_tft(_lr2021)?$")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE
        TRAIL_MATE_ESP_BOARD_T_DISPLAY_P4=1)
elseif(TRAIL_MATE_IDF_TARGET MATCHES "^t_display_p4_amoled(_lr2021)?$")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE
        TRAIL_MATE_ESP_BOARD_T_DISPLAY_P4=1
        TRAIL_MATE_ESP_BOARD_T_DISPLAY_P4_AMOLED=1)
endif()

if(TRAIL_MATE_IDF_TARGET MATCHES "_lr2021$")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE TRAIL_MATE_IDF_RADIO_LR2021=1)
endif()

if(TRAIL_MATE_IDF_TARGET STREQUAL "tdeck")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE
        TRAIL_MATE_MONO_SCREEN_240X320=1)
endif()

target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
if(NOT CMAKE_BUILD_EARLY_EXPANSION AND TRAIL_MATE_THEME_PAIR)
    set(theme_output "${CMAKE_CURRENT_BINARY_DIR}/theme")
    set(theme_trust "")
    if(TRAIL_MATE_THEME_PUBLIC_KEY)
        list(APPEND theme_trust --public-key "${TRAIL_MATE_THEME_PUBLIC_KEY}")
    elseif(TRAIL_MATE_THEME_DEV)
        list(APPEND theme_trust --dev-fixture)
    endif()
    execute_process(COMMAND "${PYTHON}" -B "${TRAILMATE_ROOT}/scripts/theme_firmware.py"
                    --target "${TRAIL_MATE_IDF_TARGET}" --pair "${TRAIL_MATE_THEME_PAIR}"
                    --header "${theme_output}/theme_pair.h" ${theme_trust}
                    COMMAND_ERROR_IS_FATAL ANY)
    target_sources(${COMPONENT_LIB} PRIVATE
        "${TRAILMATE_ROOT}/platform/esp/arduino_common/src/ui/runtime/theme_runtime.cpp")
    target_include_directories(${COMPONENT_LIB} PRIVATE "${theme_output}")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE TRAIL_MATE_THEME_RUNTIME=1)
    foreach(symbol lv_image_set_src lv_obj_init_draw_rect_dsc lv_obj_init_draw_label_dsc
                   lv_obj_init_draw_line_dsc lv_obj_init_draw_arc_dsc)
        target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${symbol}")
    endforeach()
endif()
if(TRAIL_MATE_IDF_TARGET MATCHES "^t_display_p4_(tft|amoled)(_lr2021)?$")
    # LVGL introduces these references after libmain's archive scan. Keep the
    # custom allocator object reachable regardless of component archive order.
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--undefined=lv_malloc_core")
endif()
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    if(TRAIL_MATE_IDF_TARGET MATCHES "_lr2021$")
        include("${TRAILMATE_ROOT}/cmake/TrailMateRadioLib.cmake")
        trailmate_add_radiolib(trailmate_idf_radiolib)
        target_link_libraries(${COMPONENT_LIB} PRIVATE trailmate_idf_radiolib)
        include("${TRAILMATE_ROOT}/cmake/TrailMateLr2021Iq.cmake")
        trailmate_add_lr2021_iq(trailmate_idf_lr2021_iq)
        target_link_libraries(${COMPONENT_LIB} PRIVATE trailmate_idf_lr2021_iq)
    endif()
    include("${TRAILMATE_ROOT}/cmake/TrailMateTmap.cmake")
    trailmate_add_tmap()
    target_link_libraries(${COMPONENT_LIB} PUBLIC tmap::tmap)
endif()
