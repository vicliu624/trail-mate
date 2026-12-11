cmake_minimum_required(VERSION 3.20)
project(TrailMateLinuxLvgl LANGUAGES C CXX)
include(CTest)
include(GNUInstallDirs)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/TrailMateTmapProducer.cmake")
set(CMAKE_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
set(TRAIL_MATE_DATA_PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
get_filename_component(TRAIL_MATE_REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateLicenseNotices.cmake")
include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateProjectVersion.cmake")

# UX is selected by the composition; hardware dimensions and window policy are
# loaded from a device profile at runtime. No board identity enters this shell.
set(TRAIL_MATE_LINUX_UX_PACK "t_display_p4_touch" CACHE STRING "Linux LVGL UX pack")
option(TRAIL_MATE_LINUX_BUILD_APP "Build the Linux desktop executable" ON)
option(TRAIL_MATE_LINUX_ENABLE_LR2021 "Build the configurable Linux LR2021 backend" ON)
option(TRAIL_MATE_LINUX_ENABLE_ONESEG_MEDIA "Build the native 1seg video/PCM engineering composition" OFF)
option(TRAIL_MATE_LINUX_ENABLE_MEDIA "Build the shared music player with Linux PCM output" ON)
option(TRAIL_MATE_LINUX_DASHBOARD_WIDGETS "Enable the shared launcher dashboard widgets" ON)
if(TRAIL_MATE_LINUX_ENABLE_ONESEG_MEDIA)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "1seg TV requires a Linux target")
    endif()
    if(NOT TRAIL_MATE_LINUX_BUILD_APP)
        message(FATAL_ERROR "1seg TV requires TRAIL_MATE_LINUX_BUILD_APP=ON")
    endif()
    if(NOT TRAIL_MATE_LINUX_ENABLE_LR2021)
        message(FATAL_ERROR "1seg TV requires TRAIL_MATE_LINUX_ENABLE_LR2021=ON")
    endif()
    if(NOT TRAIL_MATE_LINUX_ENABLE_MEDIA)
        message(FATAL_ERROR "1seg TV requires TRAIL_MATE_LINUX_ENABLE_MEDIA=ON")
    endif()
endif()
option(TRAIL_MATE_LINUX_DEB "Enable device-owned Debian packaging" OFF)
set(TRAIL_MATE_LINUX_DEVICE_CONFIG "" CACHE FILEPATH "Device-owned CMake package description")
set(TRAIL_MATE_LINUX_PACKAGE_VERSION "${TRAIL_MATE_DEBIAN_PROJECT_VERSION}" CACHE STRING "Debian package version")
include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateLinuxGnss.cmake")
trailmate_add_linux_gnss()
add_library(trailmate_linux_device_options
    "${TRAIL_MATE_REPO_ROOT}/platform/linux/desktop/src/device_options.cpp")
target_include_directories(trailmate_linux_device_options PUBLIC
    "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include"
    "${TRAIL_MATE_REPO_ROOT}/platform/linux/desktop/include")
target_compile_features(trailmate_linux_device_options PUBLIC cxx_std_17)
target_link_libraries(trailmate_linux_device_options PUBLIC trailmate_linux_gnss_source)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(trailmate-linux-gnss-power-probe tools/gnss_power_probe.cpp)
    target_link_libraries(trailmate-linux-gnss-power-probe PRIVATE trailmate_linux_device_options)
endif()

if(TRAIL_MATE_LINUX_BUILD_APP)
    find_package(Threads REQUIRED)
    find_package(SDL2 2.0.18 REQUIRED)
    set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
    set(LV_BUILD_CONF_DIR "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include" CACHE PATH "" FORCE)
    if(NOT TARGET lvgl)
        if(EXISTS "${TRAIL_MATE_REPO_ROOT}/managed_components/lvgl__lvgl/CMakeLists.txt")
            add_subdirectory("${TRAIL_MATE_REPO_ROOT}/managed_components/lvgl__lvgl"
                "${CMAKE_CURRENT_BINARY_DIR}/lvgl" EXCLUDE_FROM_ALL)
        else()
            include(FetchContent)
            FetchContent_Declare(lvgl GIT_REPOSITORY https://github.com/lvgl/lvgl.git
                GIT_TAG v9.4.0 GIT_SHALLOW TRUE)
            FetchContent_MakeAvailable(lvgl)
        endif()
    endif()
    include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateLinuxSources.cmake")
    set(desktop_radio_options "")
    if(TRAIL_MATE_LINUX_ENABLE_LR2021)
        list(APPEND desktop_radio_options ENABLE_LR2021)
    endif()
    if(TRAIL_MATE_LINUX_ENABLE_MEDIA)
        list(APPEND desktop_radio_options ENABLE_MEDIA)
    endif()
    trailmate_add_linux_common(trailmate_desktop_linux_common ${desktop_radio_options})
    if(TRAIL_MATE_LINUX_ENABLE_LR2021 AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
        include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateLinuxRadioLib.cmake")
        trailmate_add_linux_lr2021(trailmate_linux_lr2021)
        add_executable(trailmate-linux-radio-probe tools/radio_probe.cpp)
        target_link_libraries(trailmate-linux-radio-probe PRIVATE trailmate_linux_lr2021)
        add_executable(trailmate-linux-oneseg-iq tools/oneseg_iq_probe.cpp)
        target_link_libraries(trailmate-linux-oneseg-iq PRIVATE
            trailmate_desktop_linux_common trailmate_linux_device_options)
        if(TRAIL_MATE_LINUX_ENABLE_ONESEG_MEDIA)
            include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateOneSegMedia.cmake")
            trailmate_add_oneseg_media(trailmate_linux_oneseg_media)
            target_sources(trailmate_linux_oneseg_media PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/oneseg_pcm_output.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/oneseg_tv_session.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/ui/oneseg_tv_runtime.cpp")
            target_include_directories(trailmate_linux_oneseg_media PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_music/include")
            target_link_libraries(trailmate_linux_oneseg_media PUBLIC trailmate_desktop_linux_common)
            target_link_libraries(trailmate-linux-oneseg-iq PRIVATE trailmate_linux_oneseg_media)
            target_compile_definitions(trailmate-linux-oneseg-iq PRIVATE TRAIL_MATE_ONESEG_MEDIA=1)
        endif()
        install(TARGETS trailmate-linux-oneseg-iq
            RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/trailmate" COMPONENT Runtime)
        install(PROGRAMS tools/oneseg_decode.py
            DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/trailmate"
            RENAME trailmate-linux-oneseg-decode COMPONENT Runtime)
        install(FILES tools/oneseg_ofdm_diagnostics.py tools/oneseg_ofdm_dsp.py tools/oneseg_ofdm_measurements.py tools/oneseg_synthetic_ofdm.py tools/oneseg_carrier_protocol.py
            DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/trailmate" COMPONENT Runtime)
    endif()
    trailmate_add_linux_ui_shell(trailmate_desktop_ui trailmate_desktop_linux_common
        UX_PACK "${TRAIL_MATE_LINUX_UX_PACK}")
    if(NOT TRAIL_MATE_LINUX_DASHBOARD_WIDGETS)
        target_compile_definitions(trailmate_desktop_ui PRIVATE TRAIL_MATE_DISABLE_DASHBOARD_WIDGETS=1)
    endif()
    add_library(trailmate_linux_sdl_host
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/desktop/src/sdl_lvgl_host.cpp")
    target_link_libraries(trailmate_linux_sdl_host PUBLIC
        trailmate_linux_device_options lvgl SDL2::SDL2)
    target_compile_features(trailmate_linux_sdl_host PUBLIC cxx_std_17)
    option(TRAIL_MATE_LINUX_SDL_RENDER_TESTS "Build the isolated SDL render regression" OFF)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND (BUILD_TESTING OR TRAIL_MATE_LINUX_SDL_RENDER_TESTS))
        add_executable(trailmate_linux_sdl_pixels_test tests/linux_sdl_pixels_test.cpp)
        target_compile_options(trailmate_linux_sdl_pixels_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_sdl_pixels_test PRIVATE trailmate_linux_sdl_host ${CMAKE_DL_LIBS})
        add_test(NAME linux_sdl_pixels COMMAND trailmate_linux_sdl_pixels_test)
    endif()
    add_executable(trailmate-linux src/main.cpp)
    if(TRAIL_MATE_LINUX_ENABLE_MEDIA AND TRAIL_MATE_LINUX_ENABLE_LR2021)
        target_sources(trailmate-linux PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/ui/fm_radio_app.cpp"
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/ui/fm_runtime.cpp")
        target_compile_definitions(trailmate-linux PRIVATE TRAIL_MATE_FM_RADIO=1)
    endif()
    target_compile_definitions(trailmate-linux PRIVATE
        TRAIL_MATE_LINUX_UX_PACK="${TRAIL_MATE_LINUX_UX_PACK}")
    target_link_libraries(trailmate-linux PRIVATE trailmate_desktop_ui trailmate_linux_sdl_host)
    if(TARGET trailmate_linux_oneseg_media)
        include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateBroadcastFonts.cmake")
        trailmate_add_broadcast_font_assets(trailmate-linux)
        target_sources(trailmate-linux PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/ui/oneseg_tv_app.cpp"
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/ui/oneseg_ofdm_workbench.cpp")
        target_compile_definitions(trailmate-linux PRIVATE TRAIL_MATE_ONESEG_MEDIA=1
            TRAIL_MATE_ONESEG_DECODER_PATH="${CMAKE_INSTALL_FULL_LIBEXECDIR}/trailmate/trailmate-linux-oneseg-decode")
        target_link_libraries(trailmate-linux PRIVATE trailmate_linux_oneseg_media)
    endif()
    add_executable(trailmate-linux-hardware-probe tools/hardware_probe.cpp)
    target_link_libraries(trailmate-linux-hardware-probe PRIVATE
        trailmate_desktop_ui trailmate_linux_device_options)
    if(BUILD_TESTING)
        if(TARGET trailmate-linux-oneseg-iq AND NOT CMAKE_CROSSCOMPILING)
            find_package(Python3 REQUIRED COMPONENTS Interpreter)
            add_test(NAME oneseg_probe_cli COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/oneseg_probe_cli_test.py"
                "$<TARGET_FILE:trailmate-linux-oneseg-iq>")
        endif()
        if(TARGET trailmate_linux_oneseg_media)
            add_executable(trailmate_broadcast_font_test
                "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/tests/agenda/test_font_binary.cpp")
            target_compile_options(trailmate_broadcast_font_test PRIVATE -UNDEBUG)
            target_link_libraries(trailmate_broadcast_font_test PRIVATE lvgl)
            add_dependencies(trailmate_broadcast_font_test trailmate_oneseg_content_font)
            add_test(NAME oneseg_broadcast_font COMMAND trailmate_broadcast_font_test
                "${TRAIL_MATE_ONESEG_BROADCAST_FONT_EFFECTIVE}"
                "${TRAIL_MATE_REPO_ROOT}/packs/ja-broadcast/fonts/ja-broadcast-cjk/charset.txt")
            add_executable(trailmate_bundled_font_root_test tests/linux_bundled_font_root_test.cpp)
            target_link_libraries(trailmate_bundled_font_root_test PRIVATE trailmate_desktop_ui)
            target_compile_options(trailmate_bundled_font_root_test PRIVATE -UNDEBUG)
            add_dependencies(trailmate_bundled_font_root_test trailmate_oneseg_content_font)
            add_test(NAME oneseg_bundled_font_root COMMAND trailmate_bundled_font_root_test
                "${TRAIL_MATE_ONESEG_BROADCAST_FONT_EFFECTIVE}"
                "${TRAIL_MATE_REPO_ROOT}/packs/ja-broadcast/fonts/ja-broadcast-cjk")
            add_test(NAME oneseg_bundled_font_override COMMAND trailmate_bundled_font_root_test
                "${TRAIL_MATE_ONESEG_BROADCAST_FONT_EFFECTIVE}"
                "${TRAIL_MATE_REPO_ROOT}/packs/ja-broadcast/fonts/ja-broadcast-cjk" --user-override)
            if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
                target_sources(trailmate_broadcast_font_test PRIVATE
                    "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/tests/agenda/font_memory_probe.cpp")
                target_compile_definitions(trailmate_broadcast_font_test PRIVATE AGENDA_FONT_MEMORY_PROBE=1)
                target_link_options(trailmate_broadcast_font_test PRIVATE
                    "-Wl,--wrap=lv_malloc_core" "-Wl,--wrap=lv_realloc_core" "-Wl,--wrap=lv_free_core")
            endif()
            add_executable(trailmate_oneseg_tv_page_test tests/oneseg_tv_page_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/ui/oneseg_tv_app.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/ui/oneseg_ofdm_workbench.cpp")
            target_compile_options(trailmate_oneseg_tv_page_test PRIVATE -UNDEBUG)
            target_link_libraries(trailmate_oneseg_tv_page_test PRIVATE
                trailmate_desktop_ui trailmate_linux_sdl_host trailmate_linux_oneseg_media)
            add_executable(trailmate_oneseg_receiver_views_test tests/oneseg_receiver_views_test.cpp)
            target_compile_options(trailmate_oneseg_receiver_views_test PRIVATE -UNDEBUG)
            target_link_libraries(trailmate_oneseg_receiver_views_test PRIVATE
                trailmate_desktop_ui trailmate_linux_sdl_host trailmate_linux_oneseg_media)
            add_test(NAME oneseg_receiver_views COMMAND trailmate_oneseg_receiver_views_test)
            set_tests_properties(oneseg_receiver_views PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy" TIMEOUT 60)
            add_executable(trailmate_oneseg_receiver_workbench_test tests/oneseg_receiver_workbench_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/ui/oneseg_ofdm_workbench.cpp")
            target_compile_options(trailmate_oneseg_receiver_workbench_test PRIVATE -UNDEBUG)
            target_link_libraries(trailmate_oneseg_receiver_workbench_test PRIVATE
                trailmate_desktop_ui trailmate_linux_sdl_host trailmate_linux_oneseg_media)
            add_test(NAME oneseg_receiver_workbench COMMAND trailmate_oneseg_receiver_workbench_test)
            set_tests_properties(oneseg_receiver_workbench PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy" TIMEOUT 60)
            add_test(NAME oneseg_ofdm_workbench COMMAND trailmate_oneseg_tv_page_test
                unused-decoder unused-prefix unused-iq "${CMAKE_CURRENT_BINARY_DIR}/ofdm-workbench-review")
            set_tests_properties(oneseg_ofdm_workbench PROPERTIES
                ENVIRONMENT "TRAIL_MATE_TEST_REDRAW_ONLY=1;TRAIL_MATE_TEST_COMPARE_REDRAW=1"
                TIMEOUT 60)
            add_test(NAME oneseg_ofdm_synthetic_ui COMMAND trailmate_oneseg_tv_page_test
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/oneseg_decode.py" unused-prefix unused-iq "${CMAKE_CURRENT_BINARY_DIR}/synthetic-ofdm-review")
            set_tests_properties(oneseg_ofdm_synthetic_ui PROPERTIES ENVIRONMENT "TRAIL_MATE_TEST_SYNTHETIC_ONLY=1" TIMEOUT 60)
            add_test(NAME oneseg_ofdm_carrier_ui COMMAND trailmate_oneseg_tv_page_test
                unused-decoder unused-prefix unused-iq "${CMAKE_CURRENT_BINARY_DIR}/carrier-lesson-review")
            set_tests_properties(oneseg_ofdm_carrier_ui PROPERTIES
                ENVIRONMENT "TRAIL_MATE_TEST_CARRIER_UI=1;TRAIL_MATE_TEST_COMPARE_REDRAW=1" TIMEOUT 60)
        endif()
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/page-review")
        set(review_pages chat contacts map sky_plot team tracker calculator geocaching energy_sweep extensions settings calendar walkie_talkie)
        if(TARGET trailmate_linux_oneseg_media)
            list(APPEND review_pages oneseg_tv)
        endif()
        foreach(review_page IN LISTS review_pages)
          foreach(review_input keyboard touch)
            set(review_help_argument --page-help)
            if(review_input STREQUAL "touch")
                set(review_help_argument --page-help-touch)
            endif()
            add_test(NAME linux_device_page_help_${review_page}_${review_input}
                COMMAND trailmate-linux --profile "${TRAIL_MATE_REPO_ROOT}/boards/t_display_cm0/device.conf"
                    --windowed --quit-after-ms 4800 --open-app ${review_page} ${review_help_argument}
                    --screenshot "${CMAKE_CURRENT_BINARY_DIR}/page-review/${review_page}-${review_input}.bmp")
            set_tests_properties(linux_device_page_help_${review_page}_${review_input} PROPERTIES ENVIRONMENT
                "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;TRAIL_MATE_LORA_DISABLE=1;TRAIL_MATE_LORA_SIMULATED=0;TRAIL_MATE_GPS_DEMO_DEFAULTS=0;TRAIL_MATE_DEMO_WORLD=0;TRAIL_MATE_RUNTIME_MODE=local;XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/page-review/state/${review_page}-${review_input}/config;XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/page-review/state/${review_page}-${review_input}/data;XDG_CACHE_HOME=${CMAKE_CURRENT_BINARY_DIR}/page-review/state/${review_page}-${review_input}/cache")
          endforeach()
        endforeach()
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        add_executable(trailmate_tms_settings_records_test "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/tests/test_tms_settings_records.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/src/app/tms_config_codec.cpp")
        target_link_libraries(trailmate_tms_settings_records_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_tms_settings_records_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_tms_settings_records_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_tms_settings_records_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME tms_settings_records COMMAND trailmate_tms_settings_records_test)
        add_executable(trailmate_linux_settings_transaction_test tests/linux_settings_transaction_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/ui/settings_store.cpp")
        target_link_libraries(trailmate_linux_settings_transaction_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_settings_transaction_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_settings_transaction_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_settings_transaction_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_settings_transaction COMMAND trailmate_linux_settings_transaction_test)
        if(TRAIL_MATE_LINUX_ENABLE_MEDIA)
            add_executable(trailmate_menu_scroll_test tests/menu_scroll_test.cpp)
            target_link_libraries(trailmate_menu_scroll_test PRIVATE trailmate_desktop_ui trailmate_linux_sdl_host)
            target_compile_options(trailmate_menu_scroll_test PRIVATE -UNDEBUG)
            add_test(NAME t_display_menu_scroll COMMAND trailmate_menu_scroll_test "${CMAKE_CURRENT_BINARY_DIR}/menu-scroll-review")
            set_tests_properties(t_display_menu_scroll PROPERTIES TIMEOUT 30)
            add_executable(trailmate_p4_fm_page_test tests/p4_fm_page_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/screens/fm/fm_page.cpp")
            target_link_libraries(trailmate_p4_fm_page_test PRIVATE trailmate_desktop_ui trailmate_linux_sdl_host)
            target_compile_options(trailmate_p4_fm_page_test PRIVATE -UNDEBUG)
            target_compile_definitions(trailmate_p4_fm_page_test PRIVATE TRAIL_MATE_EXTERNAL_FM_RUNTIME=1)
            add_test(NAME p4_fm_page_landscape COMMAND trailmate_p4_fm_page_test 1168 540 "${CMAKE_CURRENT_BINARY_DIR}/p4-fm-page-review/landscape")
            add_test(NAME p4_fm_page_portrait COMMAND trailmate_p4_fm_page_test 540 1168 "${CMAKE_CURRENT_BINARY_DIR}/p4-fm-page-review/portrait")
            set_tests_properties(p4_fm_page_landscape p4_fm_page_portrait PROPERTIES TIMEOUT 30)
            add_custom_target(trailmate_p4_fm_ui_validation DEPENDS trailmate_p4_fm_page_test trailmate-linux
                trailmate_fm_radio_page_test trailmate_fm_session_test trailmate_fm_pcm_output_test)
            add_executable(trailmate_linux_pending_call_path_test tests/linux_pending_call_path_test.cpp)
            target_link_libraries(trailmate_linux_pending_call_path_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_pending_call_path_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_sources(trailmate_linux_pending_call_path_test PRIVATE
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_network.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_auto.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_calls.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_links.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_requests.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_resources.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_ingress.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_announce.cpp")
                target_sources(trailmate_linux_pending_call_path_test PRIVATE "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_mesh_worker.cpp")
                target_compile_options(trailmate_linux_pending_call_path_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_pending_call_path_test PRIVATE -fsanitize=address,undefined)
            endif()
            foreach(pending_case IN ITEMS resolve multihop cancel timeout ignored reset revoke
                    unknown_resolve unknown_multihop unknown_cancel unknown_timeout unknown_invalid unknown_reset unknown_revoke
                    worker_known worker_unknown)
                add_test(NAME linux_pending_call_path_${pending_case} COMMAND trailmate_linux_pending_call_path_test ${pending_case})
                set_tests_properties(linux_pending_call_path_${pending_case} PROPERTIES TIMEOUT 15
                    ENVIRONMENT "SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
            endforeach()
        endif()
        add_executable(trailmate_linux_menu_status_refresh_test tests/linux_menu_status_refresh_test.cpp)
        add_executable(trailmate_linux_keyboard_backlight_menu_test tests/linux_keyboard_backlight_menu_test.cpp)
        target_compile_options(trailmate_linux_keyboard_backlight_menu_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_keyboard_backlight_menu_test PRIVATE trailmate_desktop_ui trailmate_linux_sdl_host)
        add_test(NAME linux_keyboard_backlight_menu COMMAND trailmate_linux_keyboard_backlight_menu_test)
        add_executable(trailmate_linux_probe_session_page_test tests/linux_probe_session_page_test.cpp)
        add_executable(trailmate_linux_lora_config_transaction_test tests/linux_lora_config_transaction_test.cpp)
        target_include_directories(trailmate_linux_lora_config_transaction_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include"
            "${TRAIL_MATE_REPO_ROOT}/platform/shared/include")
        target_compile_options(trailmate_linux_lora_config_transaction_test PRIVATE -UNDEBUG)
        target_compile_features(trailmate_linux_lora_config_transaction_test PRIVATE cxx_std_17)
        add_test(NAME linux_lora_config_transaction COMMAND trailmate_linux_lora_config_transaction_test)
        if(TARGET trailmate_linux_radiolib)
            set(LR2021_RX_SOURCE "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/lr2021_radio.cpp")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                "${LR2021_RX_SOURCE}" tests/extract_linux_lr2021_rx.py)
            execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/extract_linux_lr2021_rx.py"
                "${LR2021_RX_SOURCE}" "${CMAKE_CURRENT_BINARY_DIR}/linux_lr2021_rx.inc"
                COMMAND_ERROR_IS_FATAL ANY)
            add_executable(trailmate_linux_lr2021_receive_test tests/linux_lr2021_receive_test.cpp)
            target_include_directories(trailmate_linux_lr2021_receive_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include"
                "${TRAIL_MATE_REPO_ROOT}/platform/shared/include" "${CMAKE_CURRENT_BINARY_DIR}")
            target_compile_options(trailmate_linux_lr2021_receive_test PRIVATE -UNDEBUG)
            target_link_libraries(trailmate_linux_lr2021_receive_test PRIVATE trailmate_linux_radiolib)
            add_test(NAME linux_lr2021_receive COMMAND trailmate_linux_lr2021_receive_test)
            add_executable(trailmate_idf_radio_receive_test tests/idf_radio_receive_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/esp/radio/idf_lora_radio_pump.cpp")
            target_include_directories(trailmate_idf_radio_receive_test PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/idf_radio_receive_fakes"
                "${TRAIL_MATE_REPO_ROOT}/platform/esp/radio"
                "${TRAIL_MATE_REPO_ROOT}/platform/shared/include")
            target_compile_definitions(trailmate_idf_radio_receive_test PRIVATE ESP_PLATFORM=1)
            target_compile_options(trailmate_idf_radio_receive_test PRIVATE -UNDEBUG)
            target_compile_features(trailmate_idf_radio_receive_test PRIVATE cxx_std_17)
            add_test(NAME idf_radio_receive COMMAND trailmate_idf_radio_receive_test)
            add_executable(trailmate_idf_lr2021_irq_test tests/idf_lr2021_irq_test.cpp)
            target_include_directories(trailmate_idf_lr2021_irq_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/platform/shared/include"
                "${TRAIL_MATE_REPO_ROOT}/platform/esp/idf_common/include")
            target_compile_options(trailmate_idf_lr2021_irq_test PRIVATE -UNDEBUG)
            target_link_libraries(trailmate_idf_lr2021_irq_test PRIVATE trailmate_linux_radiolib)
            add_test(NAME idf_lr2021_irq_mapping COMMAND trailmate_idf_lr2021_irq_test)
        endif()
        target_compile_definitions(trailmate_linux_probe_session_page_test PRIVATE TRAIL_MATE_PLATFORM_LINUX=1)
        target_link_libraries(trailmate_linux_probe_session_page_test PRIVATE trailmate_desktop_ui trailmate_linux_sdl_host)
        add_test(NAME linux_probe_session_page COMMAND trailmate_linux_probe_session_page_test)
        add_executable(trailmate_linux_probe_iq_page_test tests/linux_probe_session_page_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/screens/energy_sweep/energy_sweep_page_runtime.cpp")
        target_compile_definitions(trailmate_linux_probe_iq_page_test PRIVATE
            TRAIL_MATE_PLATFORM_LINUX=1 TRAIL_MATE_EXTERNAL_RADIO_IQ_RUNTIME=1)
        target_link_libraries(trailmate_linux_probe_iq_page_test PRIVATE trailmate_desktop_ui trailmate_linux_sdl_host)
        add_test(NAME linux_probe_iq_page COMMAND trailmate_linux_probe_iq_page_test)
        add_test(NAME linux_probe_iq_page_compact COMMAND trailmate_linux_probe_iq_page_test compact)
        target_link_libraries(trailmate_linux_menu_status_refresh_test PRIVATE trailmate_desktop_ui trailmate_linux_sdl_host)
        foreach(refresh_mode IN ITEMS default cached zero large)
            add_test(NAME linux_menu_status_refresh_${refresh_mode} COMMAND trailmate_linux_menu_status_refresh_test ${refresh_mode})
        endforeach()
        add_executable(trailmate_linux_wifi_profiles_test tests/linux_wifi_profiles_test.cpp)
        target_compile_options(trailmate_linux_wifi_profiles_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_wifi_profiles_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_wifi_profiles_test PRIVATE
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/platform/ui/settings_store.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/platform/ui/wifi_profile_store.cpp")
            target_compile_options(trailmate_linux_wifi_profiles_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_wifi_profiles_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_wifi_profiles COMMAND trailmate_linux_wifi_profiles_test)
        set_tests_properties(linux_wifi_profiles PROPERTIES TIMEOUT 60)
        add_executable(trailmate_reticulum_network_records_test tests/reticulum_network_records_test.cpp)
        target_compile_options(trailmate_reticulum_network_records_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_reticulum_network_records_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_reticulum_network_records_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_reticulum_network_records_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME reticulum_network_records COMMAND trailmate_reticulum_network_records_test)
        add_executable(trailmate_linux_reticulum_network_store_test tests/linux_reticulum_network_store_test.cpp)
        target_compile_options(trailmate_linux_reticulum_network_store_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_network_store_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_reticulum_network_store COMMAND trailmate_linux_reticulum_network_store_test)
        add_executable(trailmate_linux_reticulum_auto_test tests/linux_reticulum_auto_test.cpp)
        target_compile_options(trailmate_linux_reticulum_auto_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_auto_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_reticulum_auto COMMAND trailmate_linux_reticulum_auto_test
            "${TRAIL_MATE_REPO_ROOT}/tests/reticulum_gateway/auto_interface_vectors.tsv")
        add_executable(trailmate_lxmf_propagation_sync_test tests/lxmf_propagation_sync_test.cpp)
        target_compile_options(trailmate_lxmf_propagation_sync_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_lxmf_propagation_sync_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME lxmf_propagation_sync COMMAND trailmate_lxmf_propagation_sync_test)
        add_executable(trailmate_linux_reticulum_propagation_test tests/linux_reticulum_propagation_test.cpp)
        target_compile_options(trailmate_linux_reticulum_propagation_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_propagation_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_reticulum_propagation COMMAND trailmate_linux_reticulum_propagation_test)
        add_executable(trailmate_linux_reticulum_propagated_text_test tests/linux_reticulum_propagated_text_test.cpp)
        target_compile_options(trailmate_linux_reticulum_propagated_text_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_propagated_text_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_reticulum_propagated_text COMMAND trailmate_linux_reticulum_propagated_text_test)
        add_executable(trailmate_linux_reticulum_outgoing_test tests/linux_reticulum_outgoing_test.cpp)
        target_compile_options(trailmate_linux_reticulum_outgoing_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_outgoing_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_reticulum_outgoing COMMAND trailmate_linux_reticulum_outgoing_test)
        add_executable(trailmate_linux_reticulum_stamp_test tests/linux_reticulum_stamp_test.cpp)
        target_compile_options(trailmate_linux_reticulum_stamp_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_stamp_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_reticulum_stamp COMMAND trailmate_linux_reticulum_stamp_test)
        add_executable(trailmate_linux_reticulum_upload_test tests/linux_reticulum_upload_test.cpp)
        target_compile_options(trailmate_linux_reticulum_upload_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_upload_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_reticulum_upload COMMAND trailmate_linux_reticulum_upload_test)
        add_executable(trailmate_linux_reticulum_propagation_sync_test tests/linux_reticulum_propagation_sync_test.cpp)
        target_compile_options(trailmate_linux_reticulum_propagation_sync_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_propagation_sync_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_reticulum_propagation_sync COMMAND trailmate_linux_reticulum_propagation_sync_test)
        add_executable(trailmate_linux_reticulum_propagation_reference_test tests/linux_reticulum_propagation_reference_test.cpp)
        target_compile_options(trailmate_linux_reticulum_propagation_reference_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_propagation_reference_test PRIVATE trailmate_desktop_linux_common)
        add_executable(trailmate_linux_reticulum_requests_test tests/linux_reticulum_requests_test.cpp)
        target_compile_options(trailmate_linux_reticulum_requests_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_requests_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_reticulum_requests COMMAND trailmate_linux_reticulum_requests_test)
        add_executable(trailmate_linux_tms_document_test tests/linux_tms_document_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/app/linux_tms_document.cpp")
        target_compile_options(trailmate_linux_tms_document_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_tms_document_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_tms_document_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_tms_document_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_tms_document COMMAND trailmate_linux_tms_document_test)
        add_executable(trailmate_linux_tms_store_test tests/linux_tms_store_test.cpp)
        target_compile_options(trailmate_linux_tms_store_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_tms_store_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_tms_store COMMAND trailmate_linux_tms_store_test)
        add_executable(trailmate_linux_tms_lifecycle_test tests/linux_tms_lifecycle_test.cpp)
        target_compile_options(trailmate_linux_tms_lifecycle_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_tms_lifecycle_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_tms_lifecycle COMMAND trailmate_linux_tms_lifecycle_test)
        add_executable(trailmate_linux_hostlink_config_snapshot_test tests/linux_hostlink_config_snapshot_test.cpp)
        target_compile_options(trailmate_linux_hostlink_config_snapshot_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_hostlink_config_snapshot_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_hostlink_config_snapshot COMMAND trailmate_linux_hostlink_config_snapshot_test)
        add_executable(trailmate_linux_hostlink_config_transfer_test tests/linux_hostlink_config_transfer_test.cpp)
        target_compile_options(trailmate_linux_hostlink_config_transfer_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_hostlink_config_transfer_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_hostlink_config_transfer COMMAND trailmate_linux_hostlink_config_transfer_test)
        find_program(TRAIL_MATE_CONFIG_NODE_EXECUTABLE node)
        if(TRAIL_MATE_CONFIG_NODE_EXECUTABLE AND TARGET OpenSSL::Crypto)
            add_test(NAME linux_config_readiness COMMAND "${TRAIL_MATE_CONFIG_NODE_EXECUTABLE}"
                "${TRAIL_MATE_REPO_ROOT}/site/device/tests/config-ready-request.test.mjs")
            add_test(NAME linux_config_interface_capabilities COMMAND "${TRAIL_MATE_CONFIG_NODE_EXECUTABLE}"
                "${TRAIL_MATE_REPO_ROOT}/site/device/tests/config-interface-capabilities.test.mjs")
            add_test(NAME linux_hostlink_config_web_client COMMAND "${TRAIL_MATE_CONFIG_NODE_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_hostlink_config_web_client_test.mjs"
                "$<TARGET_FILE:trailmate_linux_hostlink_config_transfer_test>")
            set_tests_properties(linux_hostlink_config_web_client PROPERTIES TIMEOUT 30)
            find_program(TRAIL_MATE_CONFIG_PYTHON_EXECUTABLE python3)
            if(TRAIL_MATE_CONFIG_PYTHON_EXECUTABLE)
                add_test(NAME linux_tms_application COMMAND "${TRAIL_MATE_CONFIG_PYTHON_EXECUTABLE}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_tms_application_test.py" "$<TARGET_FILE:trailmate-linux>")
                set_tests_properties(linux_tms_application PROPERTIES TIMEOUT 45)
            endif()
        endif()
        add_executable(trailmate_linux_settings_reset_test tests/linux_settings_reset_test.cpp)
        target_compile_options(trailmate_linux_settings_reset_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_settings_reset_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_settings_reset COMMAND trailmate_linux_settings_reset_test)
        add_executable(trailmate_linux_settings_strict_read_test tests/linux_settings_strict_read_test.cpp)
        target_compile_options(trailmate_linux_settings_strict_read_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_settings_strict_read_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_settings_strict_read_test PRIVATE
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/platform/ui/settings_store.cpp")
            target_compile_options(trailmate_linux_settings_strict_read_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_settings_strict_read_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_settings_strict_read COMMAND trailmate_linux_settings_strict_read_test)
        set_tests_properties(linux_settings_reset PROPERTIES TIMEOUT 60)
        add_executable(trailmate_linux_reticulum_network_settings_test tests/linux_reticulum_network_settings_test.cpp)
        target_compile_options(trailmate_linux_reticulum_network_settings_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_network_settings_test PRIVATE trailmate_desktop_ui)
        add_test(NAME linux_reticulum_network_settings COMMAND trailmate_linux_reticulum_network_settings_test)
        add_executable(trailmate_linux_interface_access_test tests/linux_interface_access_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/esp/arduino_common/src/chat/infra/reticulum/ifac_codec.cpp")
        target_include_directories(trailmate_linux_interface_access_test PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/ifac_esp_memory" "${TRAIL_MATE_REPO_ROOT}/platform/esp/arduino_common/include")
        target_compile_definitions(trailmate_linux_interface_access_test PRIVATE ESP_PLATFORM=1)
        target_compile_options(trailmate_linux_interface_access_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_interface_access_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_interface_access COMMAND trailmate_linux_interface_access_test)
        add_executable(trailmate_linux_reticulum_tcp_test tests/linux_reticulum_tcp_test.cpp)
        target_compile_options(trailmate_linux_reticulum_tcp_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_tcp_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_reticulum_tcp_test PRIVATE
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_tcp.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/reticulum/interface_access_codec.cpp")
            target_compile_options(trailmate_linux_reticulum_tcp_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_reticulum_tcp_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_reticulum_tcp COMMAND trailmate_linux_reticulum_tcp_test)
        add_executable(trailmate_linux_reticulum_network_routes_test tests/linux_reticulum_network_routes_test.cpp)
        target_compile_options(trailmate_linux_reticulum_network_routes_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_network_routes_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_reticulum_network_routes_test PRIVATE
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_network.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_auto.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_announce.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_links.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_requests.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_resources.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_ingress.cpp")
            target_compile_options(trailmate_linux_reticulum_network_routes_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_reticulum_network_routes_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_reticulum_network_routes COMMAND trailmate_linux_reticulum_network_routes_test)
        set_tests_properties(linux_reticulum_network_routes PROPERTIES TIMEOUT 30
            ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        set_tests_properties(linux_reticulum_tcp PROPERTIES TIMEOUT 45
            ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        add_executable(trailmate_call_echo_compat_test
            "${TRAIL_MATE_REPO_ROOT}/platform/esp/common/tests/test_call_acoustic_echo_guard.cpp"
            "${TRAIL_MATE_REPO_ROOT}/platform/esp/common/src/call_acoustic_echo_guard.cpp")
        target_include_directories(trailmate_call_echo_compat_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/esp/common/include" "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_features(trailmate_call_echo_compat_test PRIVATE cxx_std_17)
        target_compile_options(trailmate_call_echo_compat_test PRIVATE -UNDEBUG)
        add_test(NAME call_echo_compat COMMAND trailmate_call_echo_compat_test)
        add_executable(trailmate_call_audio_queue_privacy_test tests/call_audio_queue_privacy_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/src/platform/ui/reticulum_call_runtime.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/src/sys/clock.cpp")
        target_include_directories(trailmate_call_audio_queue_privacy_test PRIVATE "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_features(trailmate_call_audio_queue_privacy_test PRIVATE cxx_std_17)
        target_compile_options(trailmate_call_audio_queue_privacy_test PRIVATE -UNDEBUG)
        add_test(NAME call_audio_queue_privacy COMMAND trailmate_call_audio_queue_privacy_test)
        add_executable(trailmate_call_audio_start_race_test tests/call_audio_start_race_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/src/platform/ui/reticulum_call_runtime.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/src/sys/clock.cpp")
        target_include_directories(trailmate_call_audio_start_race_test PRIVATE "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_features(trailmate_call_audio_start_race_test PRIVATE cxx_std_17)
        target_compile_options(trailmate_call_audio_start_race_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_call_audio_start_race_test PRIVATE Threads::Threads)
        add_test(NAME call_audio_start_race COMMAND trailmate_call_audio_start_race_test)
        add_executable(trailmate_call_dial_failure_test tests/call_dial_failure_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/src/platform/ui/reticulum_call_runtime.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/src/sys/clock.cpp")
        target_include_directories(trailmate_call_dial_failure_test PRIVATE "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_features(trailmate_call_dial_failure_test PRIVATE cxx_std_17)
        target_compile_options(trailmate_call_dial_failure_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_call_dial_failure_test PRIVATE Threads::Threads)
        add_test(NAME call_dial_failure COMMAND trailmate_call_dial_failure_test)
        if(TRAIL_MATE_LINUX_ENABLE_MEDIA)
            add_executable(trailmate_linux_reticulum_worker_tcp_test tests/linux_reticulum_worker_tcp_test.cpp)
            target_sources(trailmate_linux_reticulum_worker_tcp_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/presentation_sources/runtime_mesh_status_source.cpp")
            target_include_directories(trailmate_linux_reticulum_worker_tcp_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/include" "${TRAIL_MATE_REPO_ROOT}/modules/ui_presentation/include")
            target_link_libraries(trailmate_linux_reticulum_worker_tcp_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_reticulum_worker_tcp_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_sources(trailmate_linux_reticulum_worker_tcp_test PRIVATE
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_mesh_worker.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_network.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_auto.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_announce.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_links.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_requests.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_resources.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_ingress.cpp")
                target_compile_options(trailmate_linux_reticulum_worker_tcp_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_reticulum_worker_tcp_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_reticulum_worker_tcp COMMAND trailmate_linux_reticulum_worker_tcp_test)
            set_tests_properties(linux_reticulum_worker_tcp PROPERTIES TIMEOUT 45
                ENVIRONMENT "SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
            add_executable(trailmate_linux_reticulum_calls_test tests/linux_reticulum_calls_test.cpp)
            target_link_libraries(trailmate_linux_reticulum_calls_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_reticulum_calls_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_sources(trailmate_linux_reticulum_calls_test PRIVATE
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_calls.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_tcp.cpp"
                    "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/reticulum/interface_access_codec.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_links.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_requests.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_resources.cpp")
                target_compile_options(trailmate_linux_reticulum_calls_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_reticulum_calls_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_reticulum_calls COMMAND trailmate_linux_reticulum_calls_test)
            set_tests_properties(linux_reticulum_calls PROPERTIES TIMEOUT 60
                ENVIRONMENT "SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
            add_executable(trailmate_linux_call_ui_test tests/linux_call_ui_test.cpp)
            target_link_libraries(trailmate_linux_call_ui_test PRIVATE trailmate_desktop_ui trailmate_linux_sdl_host)
            target_compile_options(trailmate_linux_call_ui_test PRIVATE -UNDEBUG)
            add_test(NAME linux_call_ui COMMAND trailmate_linux_call_ui_test)
            set_tests_properties(linux_call_ui PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
            add_executable(trailmate_linux_call_audio_routes_test tests/linux_call_audio_routes_test.cpp)
            target_link_libraries(trailmate_linux_call_audio_routes_test PRIVATE trailmate_desktop_linux_common SDL2::SDL2)
            target_compile_options(trailmate_linux_call_audio_routes_test PRIVATE -UNDEBUG)
            add_test(NAME linux_call_audio_routes COMMAND trailmate_linux_call_audio_routes_test)
            set_tests_properties(linux_call_audio_routes PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")
            add_executable(trailmate_linux_call_audio_service_test tests/linux_call_audio_service_test.cpp)
            target_link_libraries(trailmate_linux_call_audio_service_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_call_audio_service_test PRIVATE -UNDEBUG)
            add_test(NAME linux_call_audio_service COMMAND trailmate_linux_call_audio_service_test)
            add_executable(trailmate_linux_call_audio_session_test tests/linux_call_audio_session_test.cpp)
            target_link_libraries(trailmate_linux_call_audio_session_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_call_audio_session_test PRIVATE -UNDEBUG)
            add_test(NAME linux_call_audio_session COMMAND trailmate_linux_call_audio_session_test)
        endif()
        add_executable(trailmate_call_runtime_compat_test
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/tests/test_reticulum_call_runtime.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/src/platform/ui/reticulum_call_runtime.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/src/sys/clock.cpp")
        target_include_directories(trailmate_call_runtime_compat_test PRIVATE "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_features(trailmate_call_runtime_compat_test PRIVATE cxx_std_17)
        target_compile_options(trailmate_call_runtime_compat_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_call_runtime_compat_test PRIVATE Threads::Threads)
        add_test(NAME call_runtime_compat COMMAND trailmate_call_runtime_compat_test)
        add_executable(trailmate_gps_status_projection_test tests/gps_status_projection_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/presentation_sources/runtime_gps_status_source.cpp")
        target_include_directories(trailmate_gps_status_projection_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_gps/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/ui_presentation/include")
        target_compile_features(trailmate_gps_status_projection_test PRIVATE cxx_std_17)
        target_compile_options(trailmate_gps_status_projection_test PRIVATE -UNDEBUG)
        add_test(NAME gps_status_projection COMMAND trailmate_gps_status_projection_test)
        add_executable(trailmate_linux_gps_status_readiness_test tests/linux_gps_status_readiness_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/presentation_sources/runtime_gps_status_source.cpp")
        target_link_libraries(trailmate_linux_gps_status_readiness_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_gps_status_readiness_test PRIVATE -UNDEBUG)
        add_test(NAME linux_gps_status_readiness COMMAND trailmate_linux_gps_status_readiness_test)
        get_target_property(trailmate_navigation_sdk_source tmap SOURCE_DIR)
        add_executable(trailmate_linux_packaged_map_test tests/linux_packaged_map_test.cpp)
        target_link_libraries(trailmate_linux_packaged_map_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_packaged_map_test PRIVATE -UNDEBUG)
        add_test(NAME linux_packaged_map_fixture COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/make_linux_packaged_map_fixture.py"
            "${trailmate_navigation_sdk_source}" "${CMAKE_CURRENT_BINARY_DIR}/linux-packaged-map.tmap")
        set_tests_properties(linux_packaged_map_fixture PROPERTIES FIXTURES_SETUP linux_packaged_map)
        add_test(NAME linux_packaged_map COMMAND trailmate_linux_packaged_map_test "${CMAKE_CURRENT_BINARY_DIR}/linux-packaged-map.tmap")
        set_tests_properties(linux_packaged_map PROPERTIES FIXTURES_REQUIRED linux_packaged_map)
        add_executable(trailmate_linux_packaged_map_ui_test tests/linux_packaged_map_ui_test.cpp)
        target_link_libraries(trailmate_linux_packaged_map_ui_test PRIVATE trailmate_desktop_ui trailmate_linux_sdl_host)
        target_compile_options(trailmate_linux_packaged_map_ui_test PRIVATE -UNDEBUG)
        add_test(NAME linux_packaged_map_ui COMMAND trailmate_linux_packaged_map_ui_test "${CMAKE_CURRENT_BINARY_DIR}/linux-packaged-map.tmap")
        set_tests_properties(linux_packaged_map_ui PROPERTIES FIXTURES_REQUIRED linux_packaged_map
            ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
        add_executable(trailmate_linux_map_search_runtime_test tests/linux_map_search_runtime_test.cpp)
        target_link_libraries(trailmate_linux_map_search_runtime_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_map_search_runtime_test PRIVATE -UNDEBUG)
        add_test(NAME linux_map_search_fixture COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/make_linux_search_fixture.py"
            "${trailmate_navigation_sdk_source}" "${CMAKE_CURRENT_BINARY_DIR}/linux-search.tmap")
        set_tests_properties(linux_map_search_fixture PROPERTIES FIXTURES_SETUP linux_search_map)
        foreach(match exact prefix)
            add_test(NAME linux_map_search_${match}_fixture COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/make_linux_search_fixture.py"
                "${trailmate_navigation_sdk_source}" "${CMAKE_CURRENT_BINARY_DIR}/linux-search-${match}.tmap" "--relevance-${match}")
            set_tests_properties(linux_map_search_${match}_fixture PROPERTIES FIXTURES_SETUP linux_search_map)
        endforeach()
        add_test(NAME linux_map_search_runtime COMMAND trailmate_linux_map_search_runtime_test
            "${CMAKE_CURRENT_BINARY_DIR}/linux-search.tmap"
            "${CMAKE_CURRENT_BINARY_DIR}/linux-search-exact.tmap"
            "${CMAKE_CURRENT_BINARY_DIR}/linux-search-prefix.tmap")
        set_tests_properties(linux_map_search_runtime PROPERTIES FIXTURES_REQUIRED linux_search_map)
        add_executable(trailmate_linux_navigation_runtime_test tests/linux_navigation_runtime_test.cpp)
        target_link_libraries(trailmate_linux_navigation_runtime_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_navigation_runtime_test PRIVATE -UNDEBUG)
        add_test(NAME linux_navigation_fixture COMMAND "${Python3_EXECUTABLE}"
            "${TRAIL_MATE_REPO_ROOT}/tests/navigation/make_fixture.py"
            "${trailmate_navigation_sdk_source}/tools" "${CMAKE_CURRENT_BINARY_DIR}/linux-navigation.tmap")
        set_tests_properties(linux_navigation_fixture PROPERTIES FIXTURES_SETUP linux_navigation_map)
        add_test(NAME linux_navigation_runtime COMMAND trailmate_linux_navigation_runtime_test "${CMAKE_CURRENT_BINARY_DIR}/linux-navigation.tmap")
        set_tests_properties(linux_navigation_runtime PROPERTIES FIXTURES_REQUIRED linux_navigation_map)
        add_executable(trailmate_linux_tracker_storage_test
            tests/linux_tracker_storage_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/ui/tracker_runtime.cpp"
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/runtime_paths.cpp")
        target_compile_features(trailmate_linux_tracker_storage_test PRIVATE cxx_std_17)
        target_compile_options(trailmate_linux_tracker_storage_test PRIVATE -UNDEBUG)
        target_include_directories(trailmate_linux_tracker_storage_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include"
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_gps/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_track_sharing/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_hostlink/include")
        add_test(NAME linux_tracker_storage COMMAND trailmate_linux_tracker_storage_test)
        add_executable(trailmate_linux_hostlink_package_install_test tests/linux_hostlink_package_install_test.cpp)
        target_link_libraries(trailmate_linux_hostlink_package_install_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_hostlink_package_install_test PRIVATE -UNDEBUG)
        add_test(NAME linux_hostlink_package_install COMMAND trailmate_linux_hostlink_package_install_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_image.jpg")
        add_executable(trailmate_linux_hostlink_package_input_test tests/linux_hostlink_package_input_test.cpp)
        add_executable(trailmate_linux_track_prepare_input_test tests/linux_track_prepare_input_test.cpp)
        add_executable(trailmate_linux_track_publication_admission_test tests/linux_track_publication_admission_test.cpp)
        add_executable(trailmate_linux_track_publication_execution_test tests/linux_track_publication_execution_test.cpp)
        add_executable(trailmate_linux_track_publication_service_test tests/linux_track_publication_service_test.cpp)
        add_executable(trailmate_linux_track_confirmation_test tests/linux_track_confirmation_test.cpp)
        add_executable(trailmate_linux_hostlink_geocaching_drafts_test tests/linux_hostlink_geocaching_drafts_test.cpp)
        target_link_libraries(trailmate_linux_hostlink_geocaching_drafts_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_hostlink_geocaching_drafts_test PRIVATE -UNDEBUG)
        foreach(scenario save resume session stale rollback restart receipt catalog ui changed)
            add_test(NAME linux_hostlink_geocaching_drafts_${scenario} COMMAND trailmate_linux_hostlink_geocaching_drafts_test ${scenario})
        endforeach()
        add_executable(trailmate_linux_track_read_test tests/linux_track_read_test.cpp)
        add_executable(trailmate_linux_tmap_creation_test tests/linux_tmap_creation_test.cpp)
        target_link_libraries(trailmate_linux_tmap_creation_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_tmap_creation_test PRIVATE -UNDEBUG)
        find_package(Python3 COMPONENTS Interpreter REQUIRED)
        set(tmap_creation_pbf "${CMAKE_CURRENT_BINARY_DIR}/tmap-creation-test.osm.pbf")
        execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/make_tmap_creation_pbf.py" "${tmap_creation_pbf}" COMMAND_ERROR_IS_FATAL ANY)
        file(CHMOD "${CMAKE_CURRENT_SOURCE_DIR}/tests/tmap_creation_contract.py" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
        foreach(scenario success failure cancel existing)
            add_test(NAME linux_tmap_creation_${scenario} COMMAND trailmate_linux_tmap_creation_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/tmap_creation_contract.py" "${tmap_creation_pbf}" ${scenario})
        endforeach()
        set(TRAIL_MATE_TMAP_TEST_PRODUCER "" CACHE FILEPATH "Host TmapTool executable for a real PBF production/read/search test")
        if(TRAIL_MATE_TMAP_TEST_PRODUCER AND NOT CMAKE_CROSSCOMPILING)
            add_test(NAME linux_tmap_creation_real COMMAND trailmate_linux_tmap_creation_test "${TRAIL_MATE_TMAP_TEST_PRODUCER}" "${tmap_creation_pbf}" real)
        endif()
        add_executable(trailmate_linux_track_read_peer_fixture tests/linux_track_read_peer_fixture.cpp)
        target_link_libraries(trailmate_linux_track_read_peer_fixture PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_track_read_peer_fixture PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_track_read_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_track_read_test PRIVATE -UNDEBUG)
        foreach(scenario op0 op1 op2 op8 op9 op10 op11 op12 op13 source forged disconnect context timeout)
            add_test(NAME linux_track_read_${scenario} COMMAND trailmate_linux_track_read_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_image.jpg" ${scenario})
        endforeach()
        target_link_libraries(trailmate_linux_track_confirmation_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_track_confirmation_test PRIVATE -UNDEBUG)
        foreach(scenario confirm import v2 forged stale unknown import_retry busy_retry media head_changed)
            add_test(NAME linux_track_confirmation_${scenario} COMMAND trailmate_linux_track_confirmation_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_image.jpg" ${scenario})
        endforeach()
        target_link_libraries(trailmate_linux_track_publication_service_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_track_publication_service_test PRIVATE -UNDEBUG)
        foreach(scenario IN ITEMS confirm v2 lost detached forged cancel cancel_idle)
            add_test(NAME linux_track_publication_service_${scenario} COMMAND trailmate_linux_track_publication_service_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_image.jpg" ${scenario})
        endforeach()
        target_link_libraries(trailmate_linux_track_publication_execution_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_track_publication_execution_test PRIVATE -UNDEBUG)
        foreach(scenario IN ITEMS confirm lost_upload lost_publish forged source cancel cancel_publish dispatch media v2 v2_lost v2_restart v2_pause v2_corrupt)
            add_test(NAME linux_track_publication_execution_${scenario} COMMAND trailmate_linux_track_publication_execution_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_image.jpg" ${scenario})
        endforeach()
        target_link_libraries(trailmate_linux_track_publication_admission_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_track_publication_admission_test PRIVATE -UNDEBUG)
        foreach(scenario IN ITEMS v1 v2 directory stale blob receipt forged)
            add_test(NAME linux_track_publication_admission_${scenario} COMMAND trailmate_linux_track_publication_admission_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_image.jpg" ${scenario})
        endforeach()
        target_link_libraries(trailmate_linux_track_prepare_input_test PRIVATE trailmate_desktop_linux_common)
        target_link_options(trailmate_linux_track_prepare_input_test PRIVATE "-Wl,--wrap=write")
        target_compile_options(trailmate_linux_track_prepare_input_test PRIVATE -UNDEBUG)
        add_test(NAME linux_track_prepare_input COMMAND trailmate_linux_track_prepare_input_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_image.jpg")
        add_test(NAME linux_track_prepare_write_failure COMMAND trailmate_linux_track_prepare_input_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_image.jpg" failure)
        target_link_libraries(trailmate_linux_hostlink_package_input_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_hostlink_package_input_test PRIVATE -UNDEBUG)
        add_test(NAME linux_hostlink_package_input COMMAND trailmate_linux_hostlink_package_input_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_image.jpg")
        add_executable(trailmate_linux_hostlink_upload_maintenance_test tests/linux_hostlink_upload_maintenance_test.cpp)
        target_link_libraries(trailmate_linux_hostlink_upload_maintenance_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_hostlink_upload_maintenance_test PRIVATE -UNDEBUG)
        add_test(NAME linux_hostlink_upload_maintenance COMMAND trailmate_linux_hostlink_upload_maintenance_test)
        add_executable(trailmate_linux_hostlink_uploads_test tests/linux_hostlink_uploads_test.cpp)
        target_link_libraries(trailmate_linux_hostlink_uploads_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_hostlink_uploads_test PRIVATE -UNDEBUG)
        add_test(NAME linux_hostlink_uploads COMMAND trailmate_linux_hostlink_uploads_test)
        add_executable(trailmate_linux_hostlink_peer_fixture tests/linux_hostlink_peer_fixture.cpp)
        add_executable(trailmate_linux_identity_restore_fixture tests/linux_identity_restore_fixture.cpp)
        target_link_libraries(trailmate_linux_identity_restore_fixture PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_identity_restore_fixture PRIVATE -UNDEBUG)
        add_executable(trailmate_linux_identity_restore_bridge_test tests/linux_identity_restore_bridge_test.cpp)
        target_link_libraries(trailmate_linux_identity_restore_bridge_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_identity_restore_bridge_test PRIVATE -UNDEBUG)
        add_test(NAME linux_identity_restore_bridge COMMAND trailmate_linux_identity_restore_bridge_test)
        target_link_libraries(trailmate_linux_hostlink_peer_fixture PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_hostlink_peer_fixture PRIVATE -UNDEBUG)
        option(TRAIL_MATE_TEST_WEB_CLIENT "Test native HostLink against the production web client (requires site npm dependencies)" OFF)
        if(TRAIL_MATE_TEST_WEB_CLIENT)
            find_program(TRAIL_MATE_NODE_EXECUTABLE node REQUIRED)
            add_test(NAME linux_tracker_web_client COMMAND "${TRAIL_MATE_NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_tracker_web_client_test.mjs" "$<TARGET_FILE:trailmate_linux_tracker_storage_test>")
            add_test(NAME linux_hostlink_web_client COMMAND "${TRAIL_MATE_NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_hostlink_web_client_test.mjs" "$<TARGET_FILE:trailmate_linux_hostlink_peer_fixture>" "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_image.jpg")
            set_tests_properties(linux_hostlink_web_client PROPERTIES TIMEOUT 30)
            add_test(NAME linux_identity_restore_web COMMAND "${TRAIL_MATE_NODE_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_identity_restore_web_test.mjs" "$<TARGET_FILE:trailmate_linux_identity_restore_fixture>")
            set_tests_properties(linux_identity_restore_web PROPERTIES TIMEOUT 90)
            add_test(NAME linux_radio_identity_web COMMAND "${TRAIL_MATE_NODE_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_radio_identity_web_test.mjs" "$<TARGET_FILE:trailmate_linux_identity_restore_fixture>")
            set_tests_properties(linux_radio_identity_web PROPERTIES TIMEOUT 90)
            add_test(NAME linux_track_catalog_web COMMAND "${TRAIL_MATE_NODE_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_track_catalog_web_test.mjs" "$<TARGET_FILE:trailmate_linux_identity_restore_fixture>")
            set_tests_properties(linux_track_catalog_web PROPERTIES TIMEOUT 30)
            add_test(NAME linux_track_snapshots_web COMMAND "${TRAIL_MATE_NODE_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_track_snapshots_web_test.mjs" "$<TARGET_FILE:trailmate_linux_identity_restore_fixture>" "$<TARGET_FILE:trailmate_linux_tracker_storage_test>")
            set_tests_properties(linux_track_snapshots_web PROPERTIES TIMEOUT 60)
            add_test(NAME linux_track_signing_web COMMAND "${TRAIL_MATE_NODE_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_track_signing_web_test.mjs" "$<TARGET_FILE:trailmate_linux_identity_restore_fixture>" "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_image.jpg")
            set_tests_properties(linux_track_signing_web PROPERTIES TIMEOUT 60)
            add_test(NAME linux_track_confirmation_web COMMAND "${TRAIL_MATE_NODE_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_track_confirmation_web_test.mjs" "$<TARGET_FILE:trailmate_linux_identity_restore_fixture>")
            set_tests_properties(linux_track_confirmation_web PROPERTIES TIMEOUT 60)
            add_test(NAME linux_track_read_web COMMAND "${TRAIL_MATE_NODE_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_track_read_web_test.mjs" "$<TARGET_FILE:trailmate_linux_track_read_peer_fixture>" "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_image.jpg")
            set_tests_properties(linux_track_read_web PROPERTIES TIMEOUT 60)
            add_test(NAME linux_hostlink_geocaching_drafts_web COMMAND "${TRAIL_MATE_NODE_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_hostlink_geocaching_drafts_web_test.mjs" "$<TARGET_FILE:trailmate_linux_identity_restore_fixture>")
            set_tests_properties(linux_hostlink_geocaching_drafts_web PROPERTIES TIMEOUT 60)
            add_test(NAME linux_track_directories_web COMMAND "${TRAIL_MATE_NODE_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_track_directories_web_test.mjs" "$<TARGET_FILE:trailmate_linux_identity_restore_fixture>")
            set_tests_properties(linux_track_directories_web PROPERTIES TIMEOUT 30)
        endif()
        add_executable(trailmate_linux_hostlink_management_test tests/linux_hostlink_management_test.cpp)
        add_executable(trailmate_linux_track_snapshots_test tests/linux_track_snapshots_test.cpp)
        target_link_libraries(trailmate_linux_track_snapshots_test PRIVATE trailmate_desktop_linux_common)
        target_link_options(trailmate_linux_track_snapshots_test PRIVATE "-Wl,--wrap=flock")
        target_compile_options(trailmate_linux_track_snapshots_test PRIVATE -UNDEBUG)
        foreach(scenario IN ITEMS commit lease mutation cancel disconnect media expiry quota admission)
            add_test(NAME linux_track_snapshots_${scenario} COMMAND trailmate_linux_track_snapshots_test ${scenario})
            set_tests_properties(linux_track_snapshots_${scenario} PROPERTIES RESOURCE_LOCK linux_track_snapshot_fixture TIMEOUT 15)
        endforeach()
        foreach(compat IN ITEMS track_snapshot_files track_snapshot_service)
            add_executable(trailmate_linux_${compat}_compat "${TRAIL_MATE_REPO_ROOT}/tests/hostlink/test_${compat}.cpp")
            target_link_libraries(trailmate_linux_${compat}_compat PRIVATE trailmate_desktop_linux_common)
            target_include_directories(trailmate_linux_${compat}_compat PRIVATE "${TRAIL_MATE_REPO_ROOT}/platform/esp/common/include")
            target_compile_options(trailmate_linux_${compat}_compat PRIVATE -UNDEBUG)
            add_test(NAME linux_${compat}_compat COMMAND trailmate_linux_${compat}_compat)
        endforeach()
        target_link_libraries(trailmate_linux_hostlink_management_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_hostlink_management_test PRIVATE -UNDEBUG)
        add_test(NAME linux_hostlink_management COMMAND trailmate_linux_hostlink_management_test)
        add_executable(trailmate_linux_hostlink_protocol_test tests/linux_hostlink_protocol_test.cpp)
        target_link_libraries(trailmate_linux_hostlink_protocol_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_hostlink_protocol_test PRIVATE -UNDEBUG)
        add_test(NAME linux_hostlink_protocol COMMAND trailmate_linux_hostlink_protocol_test)
        add_executable(trailmate_linux_hostlink_lifecycle_test tests/linux_hostlink_lifecycle_test.cpp)
        target_link_libraries(trailmate_linux_hostlink_lifecycle_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_hostlink_lifecycle_test PRIVATE -UNDEBUG)
        add_test(NAME linux_hostlink_lifecycle COMMAND trailmate_linux_hostlink_lifecycle_test)
        add_executable(trailmate_linux_route_package_images_test tests/linux_route_package_images_test.cpp)
        target_link_libraries(trailmate_linux_route_package_images_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_route_package_images_test PRIVATE -UNDEBUG)
        add_test(NAME linux_route_package_images COMMAND trailmate_linux_route_package_images_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_image.jpg")
        add_executable(trailmate_linux_remote_pack_test tests/linux_remote_pack_test.cpp)
        target_link_libraries(trailmate_linux_remote_pack_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_remote_pack_test PRIVATE -UNDEBUG)
        add_test(NAME linux_remote_pack COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_pack_repository_fixture.py" "$<TARGET_FILE:trailmate_linux_remote_pack_test>")
        add_executable(trailmate_linux_http_test tests/linux_http_test.cpp)
        target_link_libraries(trailmate_linux_http_test PRIVATE trailmate_desktop_linux_common lvgl)
        target_compile_options(trailmate_linux_http_test PRIVATE -UNDEBUG)
        add_test(NAME linux_http COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_http_fixture.py" "$<TARGET_FILE:trailmate_linux_http_test>")
        add_executable(trailmate_linux_network_status_test tests/linux_network_status_test.cpp)
        target_link_libraries(trailmate_linux_network_status_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_network_status_test PRIVATE -UNDEBUG)
        add_test(NAME linux_network_status COMMAND trailmate_linux_network_status_test)
        add_executable(trailmate_linux_config_persistence_test tests/linux_config_persistence_test.cpp)
        target_link_libraries(trailmate_linux_config_persistence_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_config_persistence_test PRIVATE -UNDEBUG)
        add_test(NAME linux_config_persistence COMMAND trailmate_linux_config_persistence_test)
        add_executable(trailmate_linux_rtc_clock_test tests/linux_rtc_clock_test.cpp)
        target_link_libraries(trailmate_linux_rtc_clock_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_rtc_clock_test PRIVATE -UNDEBUG)
        add_test(NAME linux_rtc_clock COMMAND trailmate_linux_rtc_clock_test)
        add_executable(trailmate_linux_resource_pack_policy_test tests/linux_resource_pack_policy_test.cpp)
        target_link_libraries(trailmate_linux_resource_pack_policy_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_resource_pack_policy_test PRIVATE -UNDEBUG)
        add_test(NAME linux_resource_pack_policy COMMAND trailmate_linux_resource_pack_policy_test "${TRAIL_MATE_PROJECT_VERSION}")
        add_executable(trailmate_linux_resource_pack_store_test tests/linux_resource_pack_store_test.cpp)
        target_link_libraries(trailmate_linux_resource_pack_store_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_resource_pack_store_test PRIVATE -UNDEBUG)
        add_test(NAME linux_resource_pack_store COMMAND trailmate_linux_resource_pack_store_test)
        add_executable(trailmate_linux_resource_pack_root_test tests/linux_resource_pack_root_test.cpp)
        target_link_libraries(trailmate_linux_resource_pack_root_test PRIVATE trailmate_desktop_ui)
        target_compile_options(trailmate_linux_resource_pack_root_test PRIVATE -UNDEBUG)
        add_test(NAME linux_resource_pack_root COMMAND trailmate_linux_resource_pack_root_test)
        add_executable(trailmate_linux_phone_protocol_test tests/linux_phone_protocol_test.cpp)
        add_executable(trailmate_linux_phone_bluetooth_config_test tests/linux_phone_bluetooth_config_test.cpp)
        target_link_libraries(trailmate_linux_phone_bluetooth_config_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_phone_bluetooth_config_test PRIVATE -UNDEBUG)
        add_test(NAME linux_phone_bluetooth_config COMMAND trailmate_linux_phone_bluetooth_config_test)
        add_executable(trailmate_linux_application_lifecycle_test tests/linux_application_lifecycle_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/application_lifecycle.cpp")
        target_include_directories(trailmate_linux_application_lifecycle_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include")
        target_compile_features(trailmate_linux_application_lifecycle_test PRIVATE cxx_std_17)
        target_compile_options(trailmate_linux_application_lifecycle_test PRIVATE -UNDEBUG)
        add_test(NAME linux_application_lifecycle COMMAND trailmate_linux_application_lifecycle_test)
        set_tests_properties(linux_application_lifecycle PROPERTIES TIMEOUT 15)
        add_executable(trailmate_linux_time_write_test tests/linux_time_write_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/ui/time_runtime.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/src/platform/ui/timezone_profile.cpp")
        target_include_directories(trailmate_linux_time_write_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_features(trailmate_linux_time_write_test PRIVATE cxx_std_17)
        target_compile_options(trailmate_linux_time_write_test PRIVATE -UNDEBUG)
        add_test(NAME linux_time_write COMMAND trailmate_linux_time_write_test)
        target_link_libraries(trailmate_linux_phone_protocol_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_phone_protocol_test PRIVATE -UNDEBUG)
        add_test(NAME linux_phone_protocol COMMAND trailmate_linux_phone_protocol_test)
        set_tests_properties(linux_phone_protocol PROPERTIES TIMEOUT 30)
        get_target_property(phone_runtime_gio trailmate_linux_bluez TRAIL_MATE_BLUEZ_WITH_GIO)
        if(phone_runtime_gio)
            add_executable(trailmate_linux_phone_runtime_test tests/linux_phone_runtime_test.cpp)
            target_link_libraries(trailmate_linux_phone_runtime_test PRIVATE trailmate_desktop_linux_common PkgConfig::TRAIL_MATE_BLUEZ_GIO)
            target_compile_options(trailmate_linux_phone_runtime_test PRIVATE -UNDEBUG)
            add_test(NAME linux_phone_runtime COMMAND trailmate_linux_phone_runtime_test)
            set_tests_properties(linux_phone_runtime PROPERTIES TIMEOUT 30)
        endif()
    endif()
    if(TRAIL_MATE_LINUX_ENABLE_MEDIA)
        if(BUILD_TESTING)
            add_executable(trailmate_linux_audio_lifetime_test tests/linux_audio_lifetime_test.cpp)
            target_link_libraries(trailmate_linux_audio_lifetime_test PRIVATE trailmate_desktop_linux_common SDL2::SDL2)
            target_compile_options(trailmate_linux_audio_lifetime_test PRIVATE -UNDEBUG)
            add_test(NAME linux_audio_lifetime COMMAND trailmate_linux_audio_lifetime_test)
            set_tests_properties(linux_audio_lifetime PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 30)
            add_executable(trailmate_linux_audio_lifetime_gate_test tests/linux_audio_lifetime_test.cpp)
            target_link_libraries(trailmate_linux_audio_lifetime_gate_test PRIVATE trailmate_desktop_linux_common SDL2::SDL2)
            target_compile_definitions(trailmate_linux_audio_lifetime_gate_test PRIVATE TRAIL_MATE_TEST_AUDIO_LIFETIME_GATE=1)
            target_compile_options(trailmate_linux_audio_lifetime_gate_test PRIVATE -UNDEBUG)
            add_test(NAME linux_audio_lifetime_gate COMMAND trailmate_linux_audio_lifetime_gate_test)
            set_tests_properties(linux_audio_lifetime_gate PROPERTIES TIMEOUT 30)
            add_executable(trailmate_linux_audio_routes_test tests/linux_audio_routes_test.cpp)
            target_link_libraries(trailmate_linux_audio_routes_test PRIVATE trailmate_desktop_linux_common SDL2::SDL2)
            target_compile_options(trailmate_linux_audio_routes_test PRIVATE -UNDEBUG)
            add_test(NAME linux_audio_routes COMMAND trailmate_linux_audio_routes_test)
            set_tests_properties(linux_audio_routes PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 10)
            add_executable(trailmate_linux_voice_contacts_test tests/linux_voice_contacts_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/voice_contacts.cpp")
            target_link_libraries(trailmate_linux_voice_contacts_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_voice_contacts_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_voice_contacts_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_voice_contacts_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_voice_contacts COMMAND trailmate_linux_voice_contacts_test)
            set_tests_properties(linux_voice_contacts PROPERTIES
                ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
            add_executable(trailmate_linux_voice_service_test tests/linux_voice_service_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/voice_service.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/ui/voice_runtime_binding.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/chat_voice_runtime.cpp")
            add_executable(trailmate_linux_voice_mqtt_inbox_test tests/linux_voice_mqtt_inbox_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/voice_service.cpp")
            add_executable(trailmate_linux_voice_mqtt_worker_probe tests/linux_voice_mqtt_worker_probe.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/voice_service.cpp")
            target_link_libraries(trailmate_linux_voice_mqtt_worker_probe PRIVATE trailmate_desktop_linux_common SDL2::SDL2)
            target_compile_options(trailmate_linux_voice_mqtt_worker_probe PRIVATE -UNDEBUG)
            add_test(NAME linux_voice_mqtt_worker COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_voice_mqtt_worker_test.py" "$<TARGET_FILE:trailmate_linux_voice_mqtt_worker_probe>")
            target_link_libraries(trailmate_linux_voice_mqtt_inbox_test PRIVATE trailmate_desktop_linux_common SDL2::SDL2)
            target_compile_options(trailmate_linux_voice_mqtt_inbox_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_voice_mqtt_inbox_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_voice_mqtt_inbox_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_voice_mqtt_inbox COMMAND trailmate_linux_voice_mqtt_inbox_test)
            set_tests_properties(linux_voice_mqtt_inbox PROPERTIES
                ENVIRONMENT "SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
            target_link_libraries(trailmate_linux_voice_service_test PRIVATE trailmate_desktop_linux_common SDL2::SDL2)
            target_compile_options(trailmate_linux_voice_service_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_voice_service_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_voice_service_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_voice_service COMMAND trailmate_linux_voice_service_test)
            set_tests_properties(linux_voice_service PROPERTIES
                ENVIRONMENT "SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
            add_executable(trailmate_linux_vmp_session_test tests/linux_vmp_session_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/vmp_session.cpp")
            target_link_libraries(trailmate_linux_vmp_session_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_vmp_session_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_vmp_session_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_vmp_session_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_vmp_session COMMAND trailmate_linux_vmp_session_test)
            set_tests_properties(linux_vmp_session PROPERTIES
                ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
            foreach(vmp_core_test vmp_private_crypto vmp_control_auth vmp_receive_block vmp_session_state_machine)
                add_executable(trailmate_linux_${vmp_core_test}_test "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/tests/test_${vmp_core_test}.cpp")
                target_link_libraries(trailmate_linux_${vmp_core_test}_test PRIVATE trailmate_desktop_linux_common)
                target_compile_options(trailmate_linux_${vmp_core_test}_test PRIVATE -UNDEBUG)
                add_test(NAME linux_core_${vmp_core_test} COMMAND trailmate_linux_${vmp_core_test}_test)
            endforeach()
            add_executable(trailmate_linux_voice_store_test tests/linux_voice_store_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/voice_store.cpp")
            target_link_libraries(trailmate_linux_voice_store_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_voice_store_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_voice_store_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_voice_store_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_voice_store COMMAND trailmate_linux_voice_store_test)
            set_tests_properties(linux_voice_store PROPERTIES
                ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
            add_executable(trailmate_linux_vmp_inbox_test "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/tests/test_vmp_voice_inbox.cpp")
            target_link_libraries(trailmate_linux_vmp_inbox_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_vmp_inbox_test PRIVATE -UNDEBUG)
            add_test(NAME linux_vmp_inbox COMMAND trailmate_linux_vmp_inbox_test)
            add_executable(trailmate_linux_voice_audio_test tests/linux_voice_audio_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/voice_audio.cpp")
            target_link_libraries(trailmate_linux_voice_audio_test PRIVATE trailmate_desktop_linux_common trailmate_linux_codec2)
            target_compile_options(trailmate_linux_voice_audio_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_voice_audio_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_voice_audio_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_voice_audio COMMAND trailmate_linux_voice_audio_test)
            set_tests_properties(linux_voice_audio PROPERTIES
                ENVIRONMENT "SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        endif()
        add_executable(trailmate-linux-audio-probe tools/audio_probe.cpp)
        target_link_libraries(trailmate-linux-audio-probe PRIVATE trailmate_desktop_linux_common SDL2::SDL2)
        install(TARGETS trailmate-linux-audio-probe RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
            PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
            COMPONENT Runtime)
        if(BUILD_TESTING)
            add_test(NAME linux_audio_devices COMMAND trailmate-linux-audio-probe --list-devices)
            set_tests_properties(linux_audio_devices PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")
            add_test(NAME linux_audio_probe COMMAND trailmate-linux-audio-probe --capture-ms 300 --rate 8000 --play-silence)
            set_tests_properties(linux_audio_probe PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")
        endif()
        add_executable(trailmate-linux-sstv-probe tools/sstv_probe.cpp)
        target_link_libraries(trailmate-linux-sstv-probe PRIVATE trailmate_desktop_linux_common)
    endif()
    if(BUILD_TESTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(trailmate_linux_page_availability_test tests/linux_page_availability_test.cpp)
        target_link_libraries(trailmate_linux_page_availability_test PRIVATE trailmate_desktop_ui)
        add_test(NAME linux_page_availability COMMAND trailmate_linux_page_availability_test)
    endif()
    install(TARGETS trailmate-linux RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
        COMPONENT Runtime)
    find_program(TRAIL_MATE_GZIP gzip REQUIRED)
    execute_process(COMMAND "${TRAIL_MATE_GZIP}" -n -9 -c "${CMAKE_CURRENT_LIST_DIR}/trailmate-linux.1"
        OUTPUT_FILE "${CMAKE_CURRENT_BINARY_DIR}/trailmate-linux.1.gz" COMMAND_ERROR_IS_FATAL ANY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/trailmate-linux.1.gz" DESTINATION "${CMAKE_INSTALL_MANDIR}/man1"
        PERMISSIONS ${TRAIL_MATE_DATA_PERMISSIONS} COMPONENT Runtime)
    if(TARGET trailmate-linux-audio-probe)
        execute_process(COMMAND "${TRAIL_MATE_GZIP}" -n -9 -c "${CMAKE_CURRENT_LIST_DIR}/trailmate-linux-audio-probe.1"
            OUTPUT_FILE "${CMAKE_CURRENT_BINARY_DIR}/trailmate-linux-audio-probe.1.gz" COMMAND_ERROR_IS_FATAL ANY)
        install(FILES "${CMAKE_CURRENT_BINARY_DIR}/trailmate-linux-audio-probe.1.gz" DESTINATION "${CMAKE_INSTALL_MANDIR}/man1"
            PERMISSIONS ${TRAIL_MATE_DATA_PERMISSIONS} COMPONENT Runtime)
    endif()
    install(FILES "${TRAIL_MATE_REPO_ROOT}/images/logo.png"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/pixmaps" RENAME trailmate.png
        PERMISSIONS ${TRAIL_MATE_DATA_PERMISSIONS} COMPONENT Runtime)
    if(TRAIL_MATE_LINUX_DEB)
        if(NOT TRAIL_MATE_LINUX_DEVICE_CONFIG)
            message(FATAL_ERROR "Debian packaging requires TRAIL_MATE_LINUX_DEVICE_CONFIG")
        endif()
        include("${TRAIL_MATE_LINUX_DEVICE_CONFIG}")
        trailmate_install_tmap_producer(${CPACK_PACKAGE_NAME})
        install(FILES "${TRAIL_MATE_REPO_ROOT}/third_party/bzip2/LICENSE"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/${CPACK_PACKAGE_NAME}" RENAME copyright-bzip2
            PERMISSIONS ${TRAIL_MATE_DATA_PERMISSIONS} COMPONENT Runtime)
        set(CPACK_GENERATOR DEB)
        set(CPACK_STRIP_FILES ON)
        set(CPACK_PACKAGE_VERSION "${TRAIL_MATE_LINUX_PACKAGE_VERSION}")
        set(CPACK_PACKAGE_VENDOR "Trail Mate")
        set(CPACK_PACKAGE_CONTACT "Trail Mate Maintainers <vicliu624@users.noreply.github.com>")
        set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};${PROJECT_NAME};Runtime;/")
        set(CPACK_DEBIAN_PACKAGE_SECTION utils)
        set(CPACK_DEBIAN_PACKAGE_PRIORITY optional)
        set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
        set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
        set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
        set(CPACK_DEBIAN_PACKAGE_DEPENDS "ca-certificates")
        if(TRAIL_MATE_DEVICE_DEBIAN_DEPENDS)
            # Native shlibdeps cannot discover Python sidecars or device services.
            set(CPACK_DEBIAN_PACKAGE_DEPENDS "${TRAIL_MATE_DEVICE_DEBIAN_DEPENDS}")
        endif()
        if(CMAKE_CROSSCOMPILING)
            if(NOT TRAIL_MATE_DEBIAN_ARCH OR NOT TRAIL_MATE_DEVICE_DEBIAN_DEPENDS)
                message(FATAL_ERROR "Cross packages require a Debian architecture and device-owned dependencies")
            endif()
            # The device owns foreign-sysroot dependency names.
            set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS OFF)
            set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "${TRAIL_MATE_DEBIAN_ARCH}")
            set(CPACK_DEBIAN_PACKAGE_DEPENDS "${TRAIL_MATE_DEVICE_DEBIAN_DEPENDS}")
        elseif(TRAIL_MATE_TMAP_PRODUCER_DIR)
            # Analyze the native application and pinned producer explicitly so
            # CoreCLR's optional LTTng provider does not force a legacy OS ABI.
            set(native_dependency_files "$<TARGET_FILE:trailmate-linux>")
            foreach(native_target trailmate-linux-audio-probe trailmate-linux-oneseg-iq)
                if(TARGET ${native_target})
                    list(APPEND native_dependency_files "$<TARGET_FILE:${native_target}>")
                endif()
            endforeach()
            set(CPACK_PROJECT_CONFIG_FILE "${CMAKE_CURRENT_BINARY_DIR}/native-package-dependencies.cmake")
            file(GENERATE OUTPUT "${CPACK_PROJECT_CONFIG_FILE}" CONTENT
                "set(TRAIL_MATE_NATIVE_DEPENDENCY_BINARIES [==[${native_dependency_files}]==])\nset(TRAIL_MATE_NATIVE_DEPENDENCY_PRODUCER [==[${TRAIL_MATE_TMAP_PRODUCER_DIR}]==])\nset(TRAIL_MATE_NATIVE_DEPENDENCY_WORK [==[${CMAKE_CURRENT_BINARY_DIR}/native-package-dependencies]==])\ninclude([==[${CMAKE_CURRENT_LIST_DIR}/cmake/native_package_dependencies.cmake]==])\n")
            # The project script above performs strict dpkg-shlibdeps analysis.
            set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS OFF)
        endif()
        include(CPack)
    endif()
    if(BUILD_TESTING)
        add_executable(trailmate_linux_node_identity_test tests/linux_node_identity_test.cpp)
        target_link_libraries(trailmate_linux_node_identity_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_node_identity COMMAND trailmate_linux_node_identity_test)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            add_executable(trailmate_linux_vmp_ingress_test tests/linux_vmp_ingress_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/voice/vmp_control_ingress.cpp")
            target_link_libraries(trailmate_linux_vmp_ingress_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_vmp_ingress_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_vmp_ingress_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_vmp_ingress_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_vmp_ingress COMMAND trailmate_linux_vmp_ingress_test)
            add_executable(trailmate_linux_vmp_radio_test tests/linux_vmp_radio_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/vmp_radio.cpp")
            target_link_libraries(trailmate_linux_vmp_radio_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_vmp_radio_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_vmp_radio_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_vmp_radio_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_vmp_radio COMMAND trailmate_linux_vmp_radio_test)
            set_tests_properties(linux_vmp_radio PROPERTIES
                ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
            add_executable(trailmate_linux_gpio_power_test tests/linux_gpio_power_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/gpio_power.cpp")
            target_link_libraries(trailmate_linux_gpio_power_test PRIVATE trailmate_linux_gnss_source)
            target_compile_options(trailmate_linux_gpio_power_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_gpio_power_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_gpio_power_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_gpio_power COMMAND trailmate_linux_gpio_power_test)
            add_executable(trailmate_linux_battery_monitor_test tests/linux_battery_monitor_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/battery_monitor.cpp")
            target_link_libraries(trailmate_linux_battery_monitor_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_battery_monitor_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_battery_monitor_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_battery_monitor_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_battery_monitor COMMAND trailmate_linux_battery_monitor_test)
            add_executable(trailmate_linux_geocaching_offline_source_test tests/linux_geocaching_offline_source_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/geocaching_source.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/geocaching_offline_cache.cpp")
            target_link_libraries(trailmate_linux_geocaching_offline_source_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_geocaching_offline_source_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_geocaching_offline_source_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_geocaching_offline_source_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_geocaching_offline_source COMMAND trailmate_linux_geocaching_offline_source_test
                "${TRAIL_MATE_REPO_ROOT}/modules/core_geocaching/tests/fixtures/signed-cache-v1.bin")
            set_tests_properties(linux_geocaching_offline_source PROPERTIES SKIP_RETURN_CODE 77
                ENVIRONMENT "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1")
            add_executable(trailmate_linux_geocaching_gpx_file_port_test tests/linux_geocaching_gpx_file_port_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/geocaching_gpx_file_port.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/geocaching_gpx_stage.cpp")
            target_link_libraries(trailmate_linux_geocaching_gpx_file_port_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_geocaching_gpx_file_port_test PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_geocaching_gpx_file_port_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_geocaching_gpx_file_port_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_geocaching_gpx_file_port COMMAND trailmate_linux_geocaching_gpx_file_port_test
                "${TRAIL_MATE_REPO_ROOT}/modules/core_geocaching/tests/fixtures/signed-cache-v1.bin")
            set_tests_properties(linux_geocaching_gpx_file_port PROPERTIES SKIP_RETURN_CODE 77
                ENVIRONMENT "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1")
            add_executable(trailmate_linux_backlight_test tests/linux_backlight_test.cpp)
            target_link_libraries(trailmate_linux_backlight_test PRIVATE trailmate_desktop_linux_common)
            add_test(NAME linux_backlight COMMAND trailmate_linux_backlight_test)
            add_executable(trailmate_linux_memory_monitor_test tests/linux_memory_monitor_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/memory_monitor.cpp")
            target_link_libraries(trailmate_linux_memory_monitor_test PRIVATE trailmate_desktop_linux_common)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_memory_monitor_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_memory_monitor_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_memory_monitor COMMAND trailmate_linux_memory_monitor_test)
            add_executable(trailmate_linux_storage_monitor_test tests/linux_storage_monitor_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/storage_monitor.cpp")
            target_link_libraries(trailmate_linux_storage_monitor_test PRIVATE trailmate_desktop_linux_common)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_storage_monitor_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_storage_monitor_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_storage_monitor COMMAND trailmate_linux_storage_monitor_test)
            add_executable(trailmate_linux_output_power_test tests/linux_output_power_test.cpp)
            target_link_libraries(trailmate_linux_output_power_test PRIVATE trailmate_desktop_linux_common)
            add_test(NAME linux_output_power COMMAND trailmate_linux_output_power_test)
            add_executable(trailmate_linux_screen_runtime_test tests/linux_screen_runtime_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/ui/screen_runtime.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/output_power.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/process_runner.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/desktop/src/sdl_lvgl_host.cpp")
            target_link_libraries(trailmate_linux_screen_runtime_test PRIVATE trailmate_desktop_linux_common trailmate_linux_sdl_host)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_screen_runtime_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_screen_runtime_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_screen_runtime COMMAND trailmate_linux_screen_runtime_test)
            set_tests_properties(linux_screen_runtime PROPERTIES
                ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
            add_executable(trailmate_linux_gnss_serial_test tests/linux_gnss_serial_test.cpp)
            target_link_libraries(trailmate_linux_gnss_serial_test PRIVATE trailmate_desktop_linux_common)
            add_test(NAME linux_slm_serial COMMAND trailmate_linux_gnss_serial_test nordic_slm)
            add_test(NAME linux_slm_power_serial COMMAND trailmate_linux_gnss_serial_test nordic_slm_power)
            add_test(NAME linux_nmea_serial COMMAND trailmate_linux_gnss_serial_test nmea)
        endif()
        add_executable(trailmate_linux_iio_sensors_test tests/linux_iio_sensors_test.cpp)
        add_executable(trailmate_linux_meshcore_group_test tests/linux_meshcore_group_test.cpp)
        add_executable(trailmate_linux_meshcore_nodeinfo_test tests/linux_meshcore_nodeinfo_test.cpp)
        target_link_libraries(trailmate_linux_meshcore_nodeinfo_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_meshcore_nodeinfo_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_meshcore_nodeinfo_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_meshcore_group_wire.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_meshcore_direct_wire.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/meshcore/meshcore_payload_helpers.cpp")
            target_compile_options(trailmate_linux_meshcore_nodeinfo_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_meshcore_nodeinfo_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_meshcore_nodeinfo COMMAND trailmate_linux_meshcore_nodeinfo_test)
        target_link_libraries(trailmate_linux_meshcore_group_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_meshcore_group COMMAND trailmate_linux_meshcore_group_test)
        add_executable(trailmate_linux_meshcore_identity_test tests/linux_meshcore_identity_test.cpp)
        add_executable(trailmate_linux_radio_identity_store_test tests/linux_radio_identity_store_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/mesh/linux_radio_identity_store.cpp"
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/identity_owner_lease.cpp")
        target_link_libraries(trailmate_linux_radio_identity_store_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_radio_identity_store_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_radio_identity_store_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_radio_identity_store_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_radio_identity_store COMMAND trailmate_linux_radio_identity_store_test)
        add_executable(trailmate_linux_radio_identity_replace_test tests/linux_radio_identity_replace_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/mesh/linux_radio_identity_store.cpp")
        target_link_libraries(trailmate_linux_radio_identity_replace_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_radio_identity_replace_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_radio_identity_replace_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_radio_identity_replace_test PRIVATE -fsanitize=address,undefined)
        endif()
        foreach(scenario IN ITEMS commit same rollback epoch stale busy)
            add_test(NAME linux_radio_replace_${scenario} COMMAND trailmate_linux_radio_identity_replace_test ${scenario})
        endforeach()
        add_executable(trailmate_linux_local_identity_atomic_test tests/linux_local_identity_atomic_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/mesh/linux_sqlite_mesh_identity_store.cpp")
        target_link_libraries(trailmate_linux_local_identity_atomic_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_local_identity_atomic_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_local_identity_atomic_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_local_identity_atomic_test PRIVATE -fsanitize=address,undefined)
        endif()
        foreach(scenario IN ITEMS save clear read snapshot)
            add_test(NAME linux_local_identity_${scenario} COMMAND trailmate_linux_local_identity_atomic_test ${scenario})
            set_tests_properties(linux_local_identity_${scenario} PROPERTIES TIMEOUT 20)
        endforeach()
        target_link_libraries(trailmate_linux_meshcore_identity_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_meshcore_identity COMMAND trailmate_linux_meshcore_identity_test)
        add_executable(trailmate_linux_meshcore_discovery_test tests/linux_meshcore_discovery_test.cpp)
        if(TARGET OpenSSL::Crypto)
            add_executable(trailmate_linux_node_discovery_test tests/linux_node_discovery_test.cpp)
            target_link_libraries(trailmate_linux_node_discovery_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_node_discovery_test PRIVATE -UNDEBUG)
            add_test(NAME linux_node_discovery COMMAND trailmate_linux_node_discovery_test)
        endif()
        target_link_libraries(trailmate_linux_meshcore_discovery_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_meshcore_discovery COMMAND trailmate_linux_meshcore_discovery_test)
        add_executable(trailmate_linux_meshcore_direct_test tests/linux_meshcore_direct_test.cpp)
        target_link_libraries(trailmate_linux_meshcore_direct_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_meshcore_direct COMMAND trailmate_linux_meshcore_direct_test)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            # Instrument the wire/state units themselves, not only their caller.
            target_sources(trailmate_linux_meshcore_direct_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_meshcore_direct_wire.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_meshcore_direct_state.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/meshcore/meshcore_payload_helpers.cpp")
            target_compile_options(trailmate_linux_meshcore_direct_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_meshcore_direct_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_executable(trailmate_linux_meshcore_services_test tests/linux_meshcore_services_test.cpp)
        add_executable(trailmate_desktop_identity_storage_stress_test tests/linux_identity_storage_stress_test.cpp)
        target_link_libraries(trailmate_desktop_identity_storage_stress_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_desktop_identity_storage_stress_test PRIVATE -UNDEBUG)
        add_test(NAME linux_identity_storage_stress COMMAND trailmate_desktop_identity_storage_stress_test)
        add_executable(trailmate_linux_identity_database_lock_test tests/linux_identity_database_lock_test.cpp)
        target_link_libraries(trailmate_linux_identity_database_lock_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_identity_database_lock_test PRIVATE -UNDEBUG)
        add_test(NAME linux_identity_database_lock COMMAND trailmate_linux_identity_database_lock_test)
        add_executable(trailmate_linux_reticulum_identity_test tests/linux_reticulum_identity_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/mesh/linux_reticulum_identity.cpp")
        add_executable(trailmate_linux_identity_replacement_test tests/linux_identity_replacement_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/mesh/linux_reticulum_identity.cpp")
        target_link_libraries(trailmate_linux_identity_replacement_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_identity_replacement_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_identity_replacement_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_identity_replacement_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_identity_replacement COMMAND trailmate_linux_identity_replacement_test)
        add_executable(trailmate_linux_identity_backup_test tests/linux_identity_backup_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/hostlink_identity_backup.cpp")
        target_link_libraries(trailmate_linux_identity_backup_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_identity_backup_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_identity_backup_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_identity_backup_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_identity_backup COMMAND trailmate_linux_identity_backup_test)
        target_link_libraries(trailmate_linux_reticulum_identity_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_reticulum_identity_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_reticulum_identity_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_reticulum_identity_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_reticulum_identity COMMAND trailmate_linux_reticulum_identity_test)
        set_tests_properties(linux_reticulum_identity PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        add_executable(trailmate_linux_reticulum_identity_unavailable_test tests/linux_reticulum_identity_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/mesh/linux_reticulum_identity.cpp"
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/identity_owner_lease.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp")
        target_include_directories(trailmate_linux_reticulum_identity_unavailable_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include" "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/include")
        target_compile_features(trailmate_linux_reticulum_identity_unavailable_test PRIVATE cxx_std_17)
        target_compile_options(trailmate_linux_reticulum_identity_unavailable_test PRIVATE -UNDEBUG)
        target_compile_definitions(trailmate_linux_reticulum_identity_unavailable_test PRIVATE TRAIL_MATE_RETICULUM_PARSE_ONLY=1)
        target_link_libraries(trailmate_linux_reticulum_identity_unavailable_test PRIVATE SQLite::SQLite3)
        add_test(NAME linux_reticulum_identity_unavailable COMMAND trailmate_linux_reticulum_identity_unavailable_test)
        add_executable(trailmate_linux_peer_directory_test tests/linux_peer_directory_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/peer_directory.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/mesh_peer_directory_core.cpp")
        target_link_libraries(trailmate_linux_peer_directory_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_peer_directory_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_peer_directory_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_peer_directory_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_peer_directory COMMAND trailmate_linux_peer_directory_test)
        add_executable(trailmate_linux_reticulum_peers_test tests/linux_reticulum_peers_test.cpp)
        target_link_libraries(trailmate_linux_reticulum_peers_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_reticulum_peers_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_reticulum_peers_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_reticulum_ingress.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/lxmf/lxmf_announce_projection.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/lxmf/lxmf_destination_registry.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/lxmf/lxmf_peer_directory.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/usecase/contact_service.cpp")
            target_compile_options(trailmate_linux_reticulum_peers_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_reticulum_peers_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_reticulum_peers COMMAND trailmate_linux_reticulum_peers_test)
        set_tests_properties(linux_reticulum_peers PROPERTIES SKIP_RETURN_CODE 77
            ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        set_tests_properties(linux_peer_directory PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        add_executable(trailmate_reticulum_path_request_wire_test tests/reticulum_path_request_wire_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/reticulum/path_request_wire.cpp")
        target_link_libraries(trailmate_reticulum_path_request_wire_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_reticulum_path_request_wire_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_reticulum_path_request_wire_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_reticulum_path_request_wire_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_reticulum_path_request_wire COMMAND trailmate_reticulum_path_request_wire_test)
        set(reticulum_announce_fixture "${TRAIL_MATE_REPO_ROOT}/tests/reticulum_conformance/fixtures/microreticulum_announce_vectors.json")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${reticulum_announce_fixture}")
        file(READ "${reticulum_announce_fixture}" reticulum_fixture_json)
        string(JSON reticulum_fixture_count LENGTH "${reticulum_fixture_json}" vectors)
        math(EXPR reticulum_fixture_last "${reticulum_fixture_count} - 1")
        file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/reticulum_announce_vectors.inc" "")
        foreach(index RANGE 0 ${reticulum_fixture_last})
            string(JSON raw GET "${reticulum_fixture_json}" vectors ${index} raw_hex)
            string(JSON fixture_name GET "${reticulum_fixture_json}" vectors ${index} name)
            if(fixture_name STREQUAL "microreticulum_direct_ratchet_announce")
                file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/reticulum_announce_contact.inc" "\"${raw}\"\n")
            endif()
            file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/reticulum_announce_vectors.inc" "\"${raw}\",\n")
            if(index EQUAL 0)
                file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/reticulum_announce_first.inc" "\"${raw}\"\n")
            endif()
        endforeach()
        add_executable(trailmate_linux_reticulum_ingress_test tests/linux_reticulum_ingress_test.cpp)
        target_include_directories(trailmate_linux_reticulum_ingress_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
        target_link_libraries(trailmate_linux_reticulum_ingress_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_reticulum_ingress_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_reticulum_ingress_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_reticulum_ingress.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/reticulum/announce_verifier.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/lxmf/lxmf_path_manager.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/lxmf/lxmf_transport_runtime.cpp")
            target_compile_options(trailmate_linux_reticulum_ingress_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_reticulum_ingress_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_reticulum_ingress COMMAND trailmate_linux_reticulum_ingress_test)
        set_tests_properties(linux_reticulum_ingress PROPERTIES SKIP_RETURN_CODE 77
            ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        add_executable(trailmate_reticulum_allocator_test tests/reticulum_allocator_test.cpp)
        target_include_directories(trailmate_reticulum_allocator_test PRIVATE tests/reticulum_psram_fakes
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include" "${TRAIL_MATE_REPO_ROOT}/platform/esp/arduino_common/include")
        target_compile_features(trailmate_reticulum_allocator_test PRIVATE cxx_std_17)
        target_compile_definitions(trailmate_reticulum_allocator_test PRIVATE ESP_PLATFORM=1)
        target_compile_options(trailmate_reticulum_allocator_test PRIVATE -UNDEBUG)
        add_test(NAME linux_reticulum_esp_allocator COMMAND trailmate_reticulum_allocator_test)
        foreach(agenda_part store clock)
            add_executable(trailmate_linux_agenda_${agenda_part}_test tests/linux_agenda_${agenda_part}_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/agenda_${agenda_part}.cpp")
            target_link_libraries(trailmate_linux_agenda_${agenda_part}_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_agenda_${agenda_part}_test PRIVATE -UNDEBUG)
            if(agenda_part STREQUAL "clock")
                target_sources(trailmate_linux_agenda_${agenda_part}_test PRIVATE
                    "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/ui/time_runtime.cpp")
            endif()
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_agenda_${agenda_part}_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_agenda_${agenda_part}_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_agenda_${agenda_part} COMMAND trailmate_linux_agenda_${agenda_part}_test)
            set_tests_properties(linux_agenda_${agenda_part} PROPERTIES
                ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        endforeach()
        foreach(agenda_core event_codec agenda_service recurrence_query reminder_scheduler calendar_limits)
            add_executable(trailmate_linux_core_agenda_${agenda_core}_test
                "${TRAIL_MATE_REPO_ROOT}/modules/core_agenda/tests/test_${agenda_core}.cpp")
            target_link_libraries(trailmate_linux_core_agenda_${agenda_core}_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_linux_core_agenda_${agenda_core}_test PRIVATE -UNDEBUG)
            add_test(NAME linux_core_agenda_${agenda_core} COMMAND trailmate_linux_core_agenda_${agenda_core}_test)
        endforeach()
        add_executable(trailmate_linux_agenda_source_test tests/linux_agenda_source_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/agenda_source.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/ui_presentation/src/agenda/agenda_workspace_model.cpp")
        target_link_libraries(trailmate_linux_agenda_source_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_agenda_source_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_agenda_source_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_agenda_source_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_agenda_source COMMAND trailmate_linux_agenda_source_test)
        set_tests_properties(linux_agenda_source PROPERTIES
            ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        add_executable(trailmate_linux_meshcore_verification_test tests/linux_meshcore_verification_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_meshcore_verification.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/ui_key_verification_runtime/src/key_verification_action_sink.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/ui_key_verification_runtime/src/key_verification_presentation_source.cpp")
        target_link_libraries(trailmate_linux_meshcore_verification_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_meshcore_verification_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_meshcore_verification_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_raw_lora_mesh_adapter.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_meshcore_direct_wire.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/meshcore/meshcore_payload_helpers.cpp")
            target_compile_options(trailmate_linux_meshcore_verification_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_meshcore_verification_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_meshcore_verification COMMAND trailmate_linux_meshcore_verification_test)
        set_tests_properties(linux_meshcore_verification PROPERTIES
            ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        target_link_libraries(trailmate_linux_meshcore_services_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_meshcore_services COMMAND trailmate_linux_meshcore_services_test)
        add_executable(trailmate_linux_radio_recovery_test tests/linux_radio_recovery_test.cpp)
        target_link_libraries(trailmate_linux_radio_recovery_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_radio_recovery COMMAND trailmate_linux_radio_recovery_test)
        add_executable(trailmate_linux_send_result_dispatch_test tests/linux_send_result_dispatch_test.cpp)
        target_link_libraries(trailmate_linux_send_result_dispatch_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_send_result_dispatch COMMAND trailmate_linux_send_result_dispatch_test)
        add_executable(trailmate_linux_mesh_worker_test tests/linux_mesh_worker_test.cpp)
        add_executable(trailmate_linux_chat_store_durability_test tests/linux_chat_store_durability_test.cpp)
        target_compile_options(trailmate_linux_chat_store_durability_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_chat_store_durability_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_chat_store_durability COMMAND trailmate_linux_chat_store_durability_test)
        add_executable(trailmate_linux_chat_store_io_failure_test tests/linux_chat_store_io_failure_test.cpp)
        target_compile_options(trailmate_linux_chat_store_io_failure_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_chat_store_io_failure_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_chat_store_io_failure COMMAND trailmate_linux_chat_store_io_failure_test)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            foreach(store_case IN ITEMS durability io_failure)
                target_sources(trailmate_linux_chat_store_${store_case}_test PRIVATE
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_sqlite_chat_store.cpp")
                target_compile_options(trailmate_linux_chat_store_${store_case}_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_chat_store_${store_case}_test PRIVATE -fsanitize=address,undefined)
                set_tests_properties(linux_chat_store_${store_case} PROPERTIES
                    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
            endforeach()
        endif()
        add_executable(trailmate_linux_reticulum_links_test tests/linux_reticulum_links_test.cpp)
        add_executable(trailmate_linux_track_directories_test tests/linux_track_directories_test.cpp)
        target_link_libraries(trailmate_linux_track_directories_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_track_directories_test PRIVATE -UNDEBUG)
        add_test(NAME linux_track_directories COMMAND trailmate_linux_track_directories_test)
        add_executable(trailmate_linux_track_directory_pool_compat "${TRAIL_MATE_REPO_ROOT}/tests/hostlink/test_track_directory_pool.cpp")
        target_link_libraries(trailmate_linux_track_directory_pool_compat PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_track_directory_pool_compat PRIVATE -UNDEBUG)
        add_test(NAME linux_track_directory_pool_compat COMMAND trailmate_linux_track_directory_pool_compat)
        add_executable(trailmate_linux_reticulum_custom_test tests/linux_reticulum_custom_test.cpp)
        add_executable(trailmate_linux_reticulum_track_directory_test tests/linux_reticulum_track_directory_test.cpp)
        foreach(target IN ITEMS trailmate_linux_reticulum_custom_test trailmate_linux_reticulum_track_directory_test)
            target_link_libraries(${target} PRIVATE trailmate_desktop_linux_common)
            target_compile_options(${target} PRIVATE -UNDEBUG)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_sources(${target} PRIVATE
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_links.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_outgoing.cpp"
                    "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_ingress.cpp")
                target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(${target} PRIVATE -fsanitize=address,undefined)
            endif()
        endforeach()
        foreach(scenario IN ITEMS small resource reject reject_resource unknown throw wrong_author oversize wrong_destination)
            add_test(NAME linux_reticulum_custom_${scenario} COMMAND trailmate_linux_reticulum_custom_test ${scenario})
            set_tests_properties(linux_reticulum_custom_${scenario} PROPERTIES TIMEOUT 30
                ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        endforeach()
        add_test(NAME linux_reticulum_track_directory COMMAND trailmate_linux_reticulum_track_directory_test)
        set_tests_properties(linux_reticulum_track_directory PROPERTIES TIMEOUT 30
            ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        add_executable(trailmate_linux_reticulum_call_links_test tests/linux_reticulum_call_links_test.cpp)
        target_compile_options(trailmate_linux_reticulum_call_links_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_call_links_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_reticulum_call_links_test PRIVATE
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_links.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_requests.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_resources.cpp")
            target_compile_options(trailmate_linux_reticulum_call_links_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_reticulum_call_links_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_reticulum_call_links COMMAND trailmate_linux_reticulum_call_links_test)
        set_tests_properties(linux_reticulum_call_links PROPERTIES
            ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        add_executable(trailmate_linux_reticulum_send_test tests/linux_reticulum_send_test.cpp)
        add_executable(trailmate_linux_resource_wire_test tests/linux_resource_wire_test.cpp)
        target_compile_options(trailmate_linux_resource_wire_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_resource_wire_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_resource_wire COMMAND trailmate_linux_resource_wire_test)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_resource_wire_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/lxmf/lxmf_resource_wire.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/lxmf/lxmf_resource_runtime.cpp")
            target_compile_options(trailmate_linux_resource_wire_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_resource_wire_test PRIVATE -fsanitize=address,undefined)
            set_tests_properties(linux_resource_wire PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        endif()
        target_compile_options(trailmate_linux_reticulum_send_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_send_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_reticulum_send COMMAND trailmate_linux_reticulum_send_test)
        set_tests_properties(linux_reticulum_send PROPERTIES TIMEOUT 30)
        target_compile_options(trailmate_linux_reticulum_links_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_links_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_reticulum_links_test PRIVATE
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_links.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_requests.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_resources.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/lxmf/lxmf_link_manager.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/lxmf/lxmf_link_runtime.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/lxmf/lxmf_resource_runtime.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/lxmf/lxmf_incoming_envelope.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/lxmf/lxmf_delivery_runtime.cpp")
            target_sources(trailmate_linux_reticulum_links_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/lxmf/lxmf_delivery_attempt_ledger.cpp")
            target_compile_options(trailmate_linux_reticulum_links_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_reticulum_links_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_reticulum_links COMMAND trailmate_linux_reticulum_links_test)
        set_tests_properties(linux_reticulum_links PROPERTIES
            ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        target_include_directories(trailmate_linux_mesh_worker_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
        target_compile_options(trailmate_linux_mesh_worker_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_mesh_worker_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_mesh_worker COMMAND trailmate_linux_mesh_worker_test)
        set_tests_properties(linux_mesh_worker PROPERTIES TIMEOUT 20)
        add_executable(trailmate_linux_reticulum_group_worker_test tests/linux_reticulum_group_worker_test.cpp)
        target_compile_options(trailmate_linux_reticulum_group_worker_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_reticulum_group_worker_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_reticulum_group_worker_test PRIVATE
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_mesh_worker.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_network.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_links.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_reticulum_outgoing.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/chat/linux_sqlite_chat_store.cpp"
                "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/platform/ui/settings_store.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/usecase/chat_service.cpp")
            target_compile_options(trailmate_linux_reticulum_group_worker_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_reticulum_group_worker_test PRIVATE -fsanitize=address,undefined)
        endif()
        foreach(group_key_size IN ITEMS 32 64)
            add_test(NAME linux_reticulum_group_worker_${group_key_size} COMMAND trailmate_linux_reticulum_group_worker_test ${group_key_size})
            set_tests_properties(linux_reticulum_group_worker_${group_key_size} PROPERTIES TIMEOUT 30
                ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        endforeach()
        add_executable(trailmate_linux_key_verification_failure_test tests/linux_key_verification_failure_test.cpp)
        target_link_libraries(trailmate_linux_key_verification_failure_test PRIVATE trailmate_desktop_ui)
        add_test(NAME linux_key_verification_failure COMMAND trailmate_linux_key_verification_failure_test)
        target_link_libraries(trailmate_linux_iio_sensors_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_iio_sensors COMMAND trailmate_linux_iio_sensors_test)
        if(TRAIL_MATE_LINUX_ENABLE_MEDIA)
            add_executable(trailmate_linux_walkie_packet_test tests/linux_walkie_packet_test.cpp)
            target_include_directories(trailmate_linux_walkie_packet_test PRIVATE "${TRAIL_MATE_REPO_ROOT}/modules/core_walkie/include")
            target_link_libraries(trailmate_linux_walkie_packet_test PRIVATE trailmate_desktop_linux_common)
            add_test(NAME linux_walkie_packet COMMAND trailmate_linux_walkie_packet_test)
            add_executable(trailmate_linux_walkie_session_test tests/linux_walkie_session_test.cpp)
            target_include_directories(trailmate_linux_walkie_session_test PRIVATE "${TRAIL_MATE_REPO_ROOT}/modules/core_walkie/include")
            target_link_libraries(trailmate_linux_walkie_session_test PRIVATE trailmate_desktop_linux_common)
            add_test(NAME linux_walkie_session COMMAND trailmate_linux_walkie_session_test)
            add_executable(trailmate_linux_walkie_service_test tests/linux_walkie_service_test.cpp)
            target_link_libraries(trailmate_linux_walkie_service_test PRIVATE trailmate_desktop_linux_common)
            add_test(NAME linux_walkie_service COMMAND trailmate_linux_walkie_service_test)
            set_tests_properties(linux_walkie_service PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")
            add_executable(trailmate_linux_exclusive_focus_test tests/linux_exclusive_focus_test.cpp)
            target_link_libraries(trailmate_linux_exclusive_focus_test PRIVATE trailmate_desktop_linux_common)
            add_test(NAME linux_exclusive_focus COMMAND trailmate_linux_exclusive_focus_test)
            set_tests_properties(linux_exclusive_focus PROPERTIES TIMEOUT 10)
            add_executable(trailmate_linux_legacy_focus_test "${TRAIL_MATE_REPO_ROOT}/tests/music/test_focus.cpp")
            target_link_libraries(trailmate_linux_legacy_focus_test PRIVATE trailmate_desktop_linux_common)
            add_test(NAME linux_legacy_focus COMMAND trailmate_linux_legacy_focus_test)
            add_executable(trailmate_linux_sstv_core_test tests/linux_sstv_core_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/modules/core_sstv/src/cordic.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_sstv/src/decode_sstv.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_sstv/src/half_band_filter2.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/core_sstv/src/receiver.cpp")
            target_include_directories(trailmate_linux_sstv_core_test PRIVATE "${TRAIL_MATE_REPO_ROOT}/modules/core_sstv/include")
            target_compile_features(trailmate_linux_sstv_core_test PRIVATE cxx_std_17)
            if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
                target_compile_options(trailmate_linux_sstv_core_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                target_link_options(trailmate_linux_sstv_core_test PRIVATE -fsanitize=address,undefined)
            endif()
            add_test(NAME linux_sstv_core COMMAND trailmate_linux_sstv_core_test "${CMAKE_CURRENT_BINARY_DIR}/sstv-test.pcm")
            set_tests_properties(linux_sstv_core PROPERTIES FIXTURES_SETUP sstv_pcm
                ENVIRONMENT "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1")
            add_executable(trailmate_linux_sstv_service_test tests/linux_sstv_service_test.cpp)
            target_link_libraries(trailmate_linux_sstv_service_test PRIVATE trailmate_desktop_linux_common)
            add_test(NAME linux_sstv_service COMMAND trailmate_linux_sstv_service_test
                "${CMAKE_CURRENT_BINARY_DIR}/sstv-test.pcm" "${CMAKE_CURRENT_BINARY_DIR}/sstv-test.bmp")
            set_tests_properties(linux_sstv_service PROPERTIES FIXTURES_REQUIRED sstv_pcm ENVIRONMENT "SDL_AUDIODRIVER=dummy")
            add_executable(trailmate_linux_native_audio_test tests/linux_native_audio_test.cpp)
            target_link_libraries(trailmate_linux_native_audio_test PRIVATE trailmate_desktop_linux_common)
            add_test(NAME linux_native_audio COMMAND trailmate_linux_native_audio_test)
            set_tests_properties(linux_native_audio PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")
            add_executable(trailmate_linux_quick_controls_test tests/linux_quick_controls_test.cpp)
            target_link_libraries(trailmate_linux_quick_controls_test PRIVATE trailmate_desktop_linux_common lvgl)
            add_test(NAME linux_quick_controls COMMAND trailmate_linux_quick_controls_test)
            set_tests_properties(linux_quick_controls PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")
            add_executable(trailmate_linux_music_service_test tests/linux_music_service_test.cpp)
            target_link_libraries(trailmate_linux_music_service_test PRIVATE trailmate_desktop_linux_common lvgl)
            add_test(NAME linux_music_service COMMAND trailmate_linux_music_service_test
                "${TRAIL_MATE_REPO_ROOT}/docs/sound/call.mp3")
            set_tests_properties(linux_music_service PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")
        endif()
        if(TARGET trailmate_linux_lr2021)
            add_executable(trailmate_lr2021_driver_test tests/lr2021_driver_test.cpp)
            target_include_directories(trailmate_lr2021_driver_test PRIVATE "${TRAIL_MATE_REPO_ROOT}/platform/shared/include")
            target_link_libraries(trailmate_lr2021_driver_test PRIVATE trailmate_linux_lr2021)
            add_test(NAME linux_lr2021_error_paths COMMAND trailmate_lr2021_driver_test)
            find_package(Python3 REQUIRED COMPONENTS Interpreter)
            add_test(NAME linux_oneseg_iq_probe COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/oneseg_iq_probe_test.py"
                "$<TARGET_FILE:trailmate-linux-oneseg-iq>"
                "${TRAIL_MATE_REPO_ROOT}/boards/t_display_cm0/device.conf")
            set_tests_properties(linux_oneseg_iq_probe PROPERTIES TIMEOUT 15)
            if(TRAIL_MATE_LINUX_ENABLE_ONESEG_MEDIA)
                set_tests_properties(linux_oneseg_iq_probe PROPERTIES ENVIRONMENT "TRAIL_MATE_TEST_ONESEG_MEDIA=1")
            endif()
        endif()
        add_executable(trailmate_packet_radio_coordinator_test tests/packet_radio_coordinator_test.cpp)
        target_link_libraries(trailmate_packet_radio_coordinator_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_packet_radio_coordinator COMMAND trailmate_packet_radio_coordinator_test)
        add_executable(trailmate_oneseg_radio_coordinator_test tests/oneseg_radio_coordinator_test.cpp)
        target_link_libraries(trailmate_oneseg_radio_coordinator_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_oneseg_radio_coordinator_test PRIVATE -UNDEBUG)
        add_test(NAME linux_oneseg_radio_coordinator COMMAND trailmate_oneseg_radio_coordinator_test)
        set_tests_properties(linux_oneseg_radio_coordinator PROPERTIES TIMEOUT 20)
        if(TRAIL_MATE_LINUX_ENABLE_MEDIA)
            add_executable(trailmate_fm_radio_page_test tests/fm_radio_page_test.cpp
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/ui/fm_radio_app.cpp")
            target_link_libraries(trailmate_fm_radio_page_test PRIVATE trailmate_desktop_ui trailmate_linux_sdl_host)
            target_compile_options(trailmate_fm_radio_page_test PRIVATE -UNDEBUG)
            add_test(NAME linux_fm_radio_page COMMAND trailmate_fm_radio_page_test "${CMAKE_CURRENT_BINARY_DIR}/fm-page-review")
            set_tests_properties(linux_fm_radio_page PROPERTIES TIMEOUT 30)
            add_custom_target(trailmate_linux_fm_validation DEPENDS trailmate-linux
                trailmate_fm_radio_page_test trailmate_fm_session_test trailmate_fm_pcm_output_test)
            add_executable(trailmate_fm_session_test tests/fm_session_test.cpp)
            target_link_libraries(trailmate_fm_session_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_fm_session_test PRIVATE -UNDEBUG)
            add_test(NAME linux_fm_session COMMAND trailmate_fm_session_test)
            set_tests_properties(linux_fm_session PROPERTIES TIMEOUT 20 ENVIRONMENT "SDL_AUDIODRIVER=dummy")
            add_executable(trailmate_fm_pcm_output_test tests/fm_pcm_output_test.cpp)
            target_link_libraries(trailmate_fm_pcm_output_test PRIVATE trailmate_desktop_linux_common)
            target_compile_options(trailmate_fm_pcm_output_test PRIVATE -UNDEBUG)
            add_test(NAME linux_fm_pcm_output COMMAND trailmate_fm_pcm_output_test)
            set_tests_properties(linux_fm_pcm_output PROPERTIES TIMEOUT 20 ENVIRONMENT "SDL_AUDIODRIVER=dummy")
        endif()
        add_executable(trailmate_fm_radio_coordinator_test tests/fm_radio_coordinator_test.cpp)
        target_link_libraries(trailmate_fm_radio_coordinator_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_fm_radio_coordinator_test PRIVATE -UNDEBUG)
        add_test(NAME linux_fm_radio_coordinator COMMAND trailmate_fm_radio_coordinator_test)
        set_tests_properties(linux_fm_radio_coordinator PROPERTIES TIMEOUT 20)
        add_custom_target(trailmate_linux_radio_validation DEPENDS trailmate-linux
            trailmate_fm_radio_coordinator_test trailmate_packet_radio_coordinator_test
            trailmate_oneseg_radio_coordinator_test)
        if(TARGET trailmate_linux_lr2021)
            add_dependencies(trailmate_linux_radio_validation trailmate_lr2021_driver_test trailmate-linux-oneseg-iq)
        endif()
        add_executable(trailmate_linux_geocaching_draft_store_test tests/linux_geocaching_draft_store_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/geocaching_draft_store.cpp")
        target_include_directories(trailmate_linux_geocaching_draft_store_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/modules/core_geocaching/include")
        target_link_libraries(trailmate_linux_geocaching_draft_store_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_geocaching_draft_store_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_geocaching_draft_store_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_geocaching_draft_store COMMAND trailmate_linux_geocaching_draft_store_test)
        add_executable(trailmate_linux_geocaching_source_test tests/linux_geocaching_source_test.cpp)
        target_link_libraries(trailmate_linux_geocaching_source_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_geocaching_source COMMAND trailmate_linux_geocaching_source_test)
        add_executable(trailmate_linux_geocaching_map_test tests/linux_geocaching_map_test.cpp)
        target_link_libraries(trailmate_linux_geocaching_map_test PRIVATE trailmate_desktop_linux_common)
        target_compile_options(trailmate_linux_geocaching_map_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_geocaching_map_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/geocaching_source.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/geocaching_draft_store.cpp")
            target_compile_options(trailmate_linux_geocaching_map_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_geocaching_map_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_geocaching_map COMMAND trailmate_linux_geocaching_map_test)
        set_tests_properties(linux_geocaching_map PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            foreach(case IN ITEMS volume_lease file_guard)
                add_executable(trailmate_linux_geocaching_${case}_test tests/linux_geocaching_${case}_test.cpp
                    "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/geocaching_volume_lease.cpp")
                if(case STREQUAL "file_guard")
                    target_sources(trailmate_linux_geocaching_${case}_test PRIVATE
                        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/geocaching_install_journal.cpp")
                endif()
                target_link_libraries(trailmate_linux_geocaching_${case}_test PRIVATE trailmate_desktop_linux_common)
                if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
                    target_compile_options(trailmate_linux_geocaching_${case}_test PRIVATE -UNDEBUG)
                    if(NOT CMAKE_CROSSCOMPILING)
                        target_compile_options(trailmate_linux_geocaching_${case}_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
                        target_link_options(trailmate_linux_geocaching_${case}_test PRIVATE -fsanitize=address,undefined)
                    endif()
                endif()
                add_test(NAME linux_geocaching_${case} COMMAND trailmate_linux_geocaching_${case}_test
                    "${TRAIL_MATE_REPO_ROOT}/modules/core_geocaching/tests/fixtures/signed-cache-v1.bin")
                set_tests_properties(linux_geocaching_${case} PROPERTIES SKIP_RETURN_CODE 77
                    ENVIRONMENT "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1")
            endforeach()
        endif()
        add_executable(trailmate_linux_geocaching_install_journal_test tests/linux_geocaching_install_journal_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/geocaching_install_journal.cpp")
        target_link_libraries(trailmate_linux_geocaching_install_journal_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_geocaching_install_journal_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_geocaching_install_journal_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_geocaching_install_journal COMMAND trailmate_linux_geocaching_install_journal_test
            "${TRAIL_MATE_REPO_ROOT}/modules/core_geocaching/tests/fixtures/signed-cache-v1.bin")
        set_tests_properties(linux_geocaching_install_journal PROPERTIES SKIP_RETURN_CODE 77
            ENVIRONMENT "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1")
        add_executable(trailmate_linux_geocaching_gpx_stage_test tests/linux_geocaching_gpx_stage_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/geocaching_gpx_stage.cpp")
        target_link_libraries(trailmate_linux_geocaching_gpx_stage_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_geocaching_gpx_stage_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_geocaching_gpx_stage_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_geocaching_gpx_stage COMMAND trailmate_linux_geocaching_gpx_stage_test
            "${TRAIL_MATE_REPO_ROOT}/modules/core_geocaching/tests/fixtures/signed-cache-v1.bin")
        set_tests_properties(linux_geocaching_gpx_stage PROPERTIES SKIP_RETURN_CODE 77
            ENVIRONMENT "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1")
        add_executable(trailmate_linux_geocaching_record_store_test tests/linux_geocaching_record_store_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/geocaching_record_store.cpp")
        target_link_libraries(trailmate_linux_geocaching_record_store_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_geocaching_record_store_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_geocaching_record_store_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_geocaching_record_store COMMAND trailmate_linux_geocaching_record_store_test
            "${TRAIL_MATE_REPO_ROOT}/modules/core_geocaching/tests/fixtures/signed-cache-v1.bin")
        set_tests_properties(linux_geocaching_record_store PROPERTIES SKIP_RETURN_CODE 77
            ENVIRONMENT "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1")
        add_executable(trailmate_linux_geocaching_crypto_test tests/linux_geocaching_crypto_test.cpp)
        target_link_libraries(trailmate_linux_geocaching_crypto_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_geocaching_crypto COMMAND trailmate_linux_geocaching_crypto_test
            "${TRAIL_MATE_REPO_ROOT}/modules/core_geocaching/tests/fixtures/signed-cache-v1.bin"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_geocaching/tests/fixtures/identity-hashes.bin")
        add_executable(trailmate_linux_geocaching_crypto_unavailable_test tests/linux_geocaching_crypto_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/geocaching_crypto.cpp")
        target_include_directories(trailmate_linux_geocaching_crypto_unavailable_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_geocaching/include")
        target_compile_features(trailmate_linux_geocaching_crypto_unavailable_test PRIVATE cxx_std_17)
        add_test(NAME linux_geocaching_crypto_unavailable COMMAND trailmate_linux_geocaching_crypto_unavailable_test
            "${TRAIL_MATE_REPO_ROOT}/modules/core_geocaching/tests/fixtures/signed-cache-v1.bin"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_geocaching/tests/fixtures/identity-hashes.bin")
        set_tests_properties(linux_geocaching_draft_store PROPERTIES
            ENVIRONMENT "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1")
        add_executable(trailmate_linux_radio_power_worker_test tests/linux_radio_power_worker_test.cpp)
        target_link_libraries(trailmate_linux_radio_power_worker_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_radio_power_worker COMMAND trailmate_linux_radio_power_worker_test)
        add_executable(trailmate_linux_window_smoke tests/window_smoke.cpp)
        add_executable(trailmate_linux_waypoint_test tests/linux_waypoint_test.cpp)
        target_link_libraries(trailmate_linux_waypoint_test PRIVATE trailmate_linux_waypoint)
        target_compile_options(trailmate_linux_waypoint_test PRIVATE -UNDEBUG)
        if(NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_waypoint_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/waypoint_store.cpp"
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/waypoint_source.cpp")
            target_compile_options(trailmate_linux_waypoint_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_waypoint_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_waypoint COMMAND trailmate_linux_waypoint_test)
        set_tests_properties(linux_waypoint PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        add_executable(trailmate_linux_agenda_ui_test tests/linux_agenda_ui_test.cpp)
        add_executable(trailmate_linux_tmap_creator_ui_test tests/linux_tmap_creator_ui_test.cpp)
        target_link_libraries(trailmate_linux_tmap_creator_ui_test PRIVATE trailmate_desktop_ui trailmate_linux_sdl_host)
        target_compile_options(trailmate_linux_tmap_creator_ui_test PRIVATE -UNDEBUG)
        add_test(NAME linux_tmap_creator_ui_p4 COMMAND trailmate_linux_tmap_creator_ui_test p4)
        add_test(NAME linux_tmap_creator_ui_compact COMMAND trailmate_linux_tmap_creator_ui_test compact)
        set_tests_properties(linux_tmap_creator_ui_p4 linux_tmap_creator_ui_compact PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
        target_link_libraries(trailmate_linux_agenda_ui_test PRIVATE trailmate_desktop_ui trailmate_linux_sdl_host)
        target_compile_options(trailmate_linux_agenda_ui_test PRIVATE -UNDEBUG)
        target_compile_definitions(trailmate_linux_agenda_ui_test PRIVATE
            TRAIL_MATE_PLATFORM_LINUX=1 TRAIL_MATE_UI_P4_TOUCH=1 GAT562_NO_PINYIN_IME=1)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_agenda_ui_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/ui/agenda_runtime_binding.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/app_runtime.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/screens/agenda/agenda_page_flow.cpp")
            target_compile_options(trailmate_linux_agenda_ui_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_agenda_ui_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_agenda_ui COMMAND trailmate_linux_agenda_ui_test "${TRAIL_MATE_REPO_ROOT}/.tmp/agenda-p4")
        set_tests_properties(linux_agenda_ui PROPERTIES ENVIRONMENT
            "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
        target_link_libraries(trailmate_linux_window_smoke PRIVATE trailmate_linux_sdl_host)
        add_test(NAME linux_lvgl_window_close COMMAND trailmate_linux_window_smoke)
        set_tests_properties(linux_lvgl_window_close PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")
    endif()
endif()

if(BUILD_TESTING)
    add_executable(trailmate_linux_radio_power_test tests/linux_radio_power_test.cpp
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/radio_power.cpp")
    target_include_directories(trailmate_linux_radio_power_test PRIVATE
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include")
    target_compile_features(trailmate_linux_radio_power_test PRIVATE cxx_std_17)
    add_test(NAME linux_radio_power COMMAND trailmate_linux_radio_power_test)
    add_executable(trailmate_linux_retry_backoff_test tests/linux_retry_backoff_test.cpp)
    target_include_directories(trailmate_linux_retry_backoff_test PRIVATE "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include")
    target_compile_features(trailmate_linux_retry_backoff_test PRIVATE cxx_std_17)
    add_test(NAME linux_retry_backoff COMMAND trailmate_linux_retry_backoff_test)
    add_executable(trailmate_linux_radio_parameters_test tests/linux_radio_parameters_test.cpp)
    target_include_directories(trailmate_linux_radio_parameters_test PRIVATE
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux"
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include")
    target_compile_features(trailmate_linux_radio_parameters_test PRIVATE cxx_std_17)
    add_test(NAME linux_radio_parameters COMMAND trailmate_linux_radio_parameters_test)
    add_executable(trailmate_linux_slm_gnss_test tests/linux_slm_gnss_test.cpp)
    target_link_libraries(trailmate_linux_slm_gnss_test PRIVATE trailmate_linux_gnss_source)
    add_test(NAME linux_slm_gnss COMMAND trailmate_linux_slm_gnss_test)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(trailmate_linux_application_paths_test tests/linux_application_paths_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/runtime_paths.cpp")
        target_include_directories(trailmate_linux_application_paths_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include")
        target_compile_features(trailmate_linux_application_paths_test PRIVATE cxx_std_17)
        add_test(NAME linux_application_paths COMMAND trailmate_linux_application_paths_test)
        add_executable(trailmate_linux_network_runtime_test
            tests/linux_network_runtime_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/process_runner.cpp"
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/network_manager_wifi.cpp")
        target_include_directories(trailmate_linux_network_runtime_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_features(trailmate_linux_network_runtime_test PRIVATE cxx_std_17)
        add_test(NAME linux_network_runtime COMMAND trailmate_linux_network_runtime_test)
        add_executable(trailmate_linux_wireless_selection_test
            tests/linux_wireless_selection_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/network_manager_wifi.cpp")
        target_include_directories(trailmate_linux_wireless_selection_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_features(trailmate_linux_wireless_selection_test PRIVATE cxx_std_17)
        add_test(NAME linux_wireless_selection COMMAND trailmate_linux_wireless_selection_test)
        add_executable(trailmate_linux_wifi_profile_cycle_test tests/linux_wifi_profile_cycle_test.cpp)
        target_include_directories(trailmate_linux_wifi_profile_cycle_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_features(trailmate_linux_wifi_profile_cycle_test PRIVATE cxx_std_17)
        target_link_libraries(trailmate_linux_wifi_profile_cycle_test PRIVATE Threads::Threads)
        add_test(NAME linux_wifi_profile_cycle COMMAND trailmate_linux_wifi_profile_cycle_test)
        add_executable(trailmate_linux_lora_receive_state_test
            tests/linux_lora_receive_state_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/ui/lora_runtime.cpp")
        target_include_directories(trailmate_linux_lora_receive_state_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_features(trailmate_linux_lora_receive_state_test PRIVATE cxx_std_17)
        target_link_libraries(trailmate_linux_lora_receive_state_test PRIVATE Threads::Threads)
        add_test(NAME linux_lora_receive_state COMMAND trailmate_linux_lora_receive_state_test)
        add_executable(trailmate_linux_meshcore_repeater_test tests/linux_meshcore_repeater_test.cpp)
        target_link_libraries(trailmate_linux_meshcore_repeater_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_meshcore_repeater COMMAND trailmate_linux_meshcore_repeater_test)
        add_executable(trailmate_linux_meshcore_repeater_adapter_test tests/linux_meshcore_repeater_adapter_test.cpp)
        target_link_libraries(trailmate_linux_meshcore_repeater_adapter_test PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_meshcore_repeater_adapter COMMAND trailmate_linux_meshcore_repeater_adapter_test)
        foreach(meshcore_case IN ITEMS group identity discovery direct services verification repeater repeater_adapter)
            if(TARGET trailmate_linux_meshcore_${meshcore_case}_test)
                target_compile_options(trailmate_linux_meshcore_${meshcore_case}_test PRIVATE -UNDEBUG)
            endif()
        endforeach()
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_sources(trailmate_linux_meshcore_repeater_test PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_meshcore_repeater.cpp")
            target_compile_options(trailmate_linux_meshcore_repeater_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_meshcore_repeater_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_executable(trailmate_linux_lora_receive_session_test
            tests/linux_lora_receive_session_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/ui/lora_receive_session.cpp")
        target_include_directories(trailmate_linux_lora_receive_session_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_definitions(trailmate_linux_lora_receive_session_test PRIVATE TRAIL_MATE_PLATFORM_LINUX=1)
        target_compile_features(trailmate_linux_lora_receive_session_test PRIVATE cxx_std_17)
        target_link_libraries(trailmate_linux_lora_receive_session_test PRIVATE Threads::Threads)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_lora_receive_session_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_lora_receive_session_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_lora_receive_session COMMAND trailmate_linux_lora_receive_session_test)
        set_tests_properties(linux_lora_receive_session PROPERTIES TIMEOUT 20)
        add_executable(trailmate_linux_radio_iq_runtime_test tests/linux_radio_iq_runtime_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/ui/radio_iq_runtime.cpp")
        target_include_directories(trailmate_linux_radio_iq_runtime_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include" "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_definitions(trailmate_linux_radio_iq_runtime_test PRIVATE TRAIL_MATE_PLATFORM_LINUX=1)
        target_compile_features(trailmate_linux_radio_iq_runtime_test PRIVATE cxx_std_17)
        target_link_libraries(trailmate_linux_radio_iq_runtime_test PRIVATE Threads::Threads)
        add_test(NAME linux_radio_iq_runtime COMMAND trailmate_linux_radio_iq_runtime_test)
        set_tests_properties(linux_radio_iq_runtime PROPERTIES TIMEOUT 20)
        add_executable(trailmate_lora_receive_session_fallback_test tests/lora_receive_session_fallback_test.cpp)
        target_include_directories(trailmate_lora_receive_session_fallback_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_features(trailmate_lora_receive_session_fallback_test PRIVATE cxx_std_17)
        add_test(NAME lora_receive_session_fallback COMMAND trailmate_lora_receive_session_fallback_test)
        add_executable(trailmate_mqtt311_codec_test tests/mqtt311_codec_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/mqtt/mqtt311_codec.cpp")
        target_include_directories(trailmate_mqtt311_codec_test PRIVATE "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/include")
        target_compile_features(trailmate_mqtt311_codec_test PRIVATE cxx_std_17)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_mqtt311_codec_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_mqtt311_codec_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME mqtt311_codec COMMAND trailmate_mqtt311_codec_test)
        add_executable(trailmate_linux_mqtt_client_probe tests/linux_mqtt_client_probe.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_mqtt_client.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/mqtt/mqtt311_codec.cpp")
        target_include_directories(trailmate_linux_mqtt_client_probe PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/include")
        target_compile_features(trailmate_linux_mqtt_client_probe PRIVATE cxx_std_17)
        target_link_libraries(trailmate_linux_mqtt_client_probe PRIVATE CURL::libcurl Threads::Threads)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_mqtt_client_probe PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_mqtt_client_probe PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_mqtt_client COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_mqtt_client_test.py" "$<TARGET_FILE:trailmate_linux_mqtt_client_probe>")
        add_executable(trailmate_linux_meshtastic_mqtt_codec_test tests/linux_meshtastic_mqtt_codec_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_meshtastic_mqtt_codec.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/mqtt/mqtt311_codec.cpp")
        target_link_libraries(trailmate_linux_meshtastic_mqtt_codec_test PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_meshtastic_mqtt_codec_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_meshtastic_mqtt_codec_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_meshtastic_mqtt_codec COMMAND trailmate_linux_meshtastic_mqtt_codec_test)
        add_executable(trailmate_linux_mesh_mqtt_bridge_probe tests/linux_mesh_mqtt_bridge_probe.cpp
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_mesh_mqtt_bridge.cpp"
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_mqtt_client.cpp"
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/chat/linux_meshtastic_mqtt_codec.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/mqtt/mqtt311_codec.cpp")
        target_link_libraries(trailmate_linux_mesh_mqtt_bridge_probe PRIVATE trailmate_desktop_linux_common)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_mesh_mqtt_bridge_probe PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_mesh_mqtt_bridge_probe PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME linux_mesh_mqtt_bridge COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_mesh_mqtt_bridge_test.py" "$<TARGET_FILE:trailmate_linux_mesh_mqtt_bridge_probe>")
        add_executable(trailmate_linux_mqtt_application_probe tests/linux_mqtt_application_probe.cpp)
        target_link_libraries(trailmate_linux_mqtt_application_probe PRIVATE trailmate_desktop_linux_common)
        add_test(NAME linux_mqtt_application COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_mqtt_application_test.py" "$<TARGET_FILE:trailmate_linux_mqtt_application_probe>")
        add_executable(trailmate_mt_pki_openssl_test tests/mt_pki_openssl_test.cpp
            "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/src/infra/meshtastic/mt_pki_crypto.cpp")
        target_include_directories(trailmate_mt_pki_openssl_test PRIVATE "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/include")
        target_compile_definitions(trailmate_mt_pki_openssl_test PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
        target_compile_features(trailmate_mt_pki_openssl_test PRIVATE cxx_std_17)
        target_link_libraries(trailmate_mt_pki_openssl_test PRIVATE OpenSSL::Crypto)
        add_test(NAME mt_pki_openssl COMMAND trailmate_mt_pki_openssl_test)
    endif()
    foreach(profile IN ITEMS menu page)
        foreach(selection IN ITEMS linux_p4 esp_p4)
            add_executable(trailmate_${selection}_${profile}_profile
                "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/tests/test_t_display_p4_${profile}_profile.cpp"
                "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/${profile}/${profile}_profile.cpp")
            target_include_directories(trailmate_${selection}_${profile}_profile PRIVATE
                "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/tests/stubs"
                "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/include")
            target_compile_features(trailmate_${selection}_${profile}_profile PRIVATE cxx_std_17)
            if(selection STREQUAL "linux_p4")
                target_compile_definitions(trailmate_${selection}_${profile}_profile PRIVATE TRAIL_MATE_UI_P4_TOUCH=1)
            else()
                target_compile_definitions(trailmate_${selection}_${profile}_profile PRIVATE TRAIL_MATE_ESP_BOARD_T_DISPLAY_P4=1)
            endif()
            add_test(NAME ${selection}_${profile}_profile COMMAND trailmate_${selection}_${profile}_profile)
        endforeach()
    endforeach()
    foreach(binding IN ITEMS target_profile target_ux_binding target_build_binding)
        add_executable(trailmate_linux_${binding}_test
            "${TRAIL_MATE_REPO_ROOT}/modules/product_composition/tests/test_${binding}.cpp"
            "${TRAIL_MATE_REPO_ROOT}/modules/product_composition/src/${binding}.cpp")
        target_include_directories(trailmate_linux_${binding}_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/modules/product_composition/include")
        target_compile_features(trailmate_linux_${binding}_test PRIVATE cxx_std_17)
        add_test(NAME linux_${binding} COMMAND trailmate_linux_${binding}_test)
    endforeach()
    add_executable(trailmate_linux_device_options_test tests/device_options_test.cpp)
    add_executable(trailmate_uconsole_profile_test tests/uconsole_profile_test.cpp
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/menu/menu_profile.cpp"
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/page/page_profile.cpp")
    target_include_directories(trailmate_uconsole_profile_test BEFORE PRIVATE
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/tests/stubs"
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/include")
    target_compile_definitions(trailmate_uconsole_profile_test PRIVATE
        TRAIL_MATE_UI_P4_TOUCH=1 TRAIL_MATE_DISABLE_DASHBOARD_WIDGETS=1)
    target_compile_options(trailmate_uconsole_profile_test PRIVATE -UNDEBUG)
    target_link_libraries(trailmate_uconsole_profile_test PRIVATE trailmate_linux_device_options)
    add_test(NAME uconsole_profile COMMAND trailmate_uconsole_profile_test
        "${TRAIL_MATE_REPO_ROOT}/boards/uconsole/device.conf")
    add_executable(trailmate_cm0_page_profile_test
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/tests/test_t_display_p4_page_profile.cpp"
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/page/page_profile.cpp")
    target_include_directories(trailmate_cm0_page_profile_test BEFORE PRIVATE
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/tests/stubs"
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/include")
    target_compile_definitions(trailmate_cm0_page_profile_test PRIVATE TRAIL_MATE_UI_P4_TOUCH=1)
    target_compile_options(trailmate_cm0_page_profile_test PRIVATE -UNDEBUG)
    add_test(NAME cm0_page_profile COMMAND trailmate_cm0_page_profile_test)
    add_executable(trailmate_linux_gamma_control_probe tests/linux_gamma_control_probe.cpp)
    target_link_libraries(trailmate_linux_gamma_control_probe PRIVATE trailmate_desktop_linux_common)
    add_test(NAME linux_gamma_control
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/linux_gamma_control_test.py"
        "$<TARGET_FILE:trailmate_linux_gamma_control_probe>")
    add_executable(trailmate_linux_keyboard_backlight_test tests/linux_keyboard_backlight_test.cpp)
    target_link_libraries(trailmate_linux_keyboard_backlight_test PRIVATE trailmate_desktop_linux_common trailmate_linux_device_options)
    target_compile_options(trailmate_linux_keyboard_backlight_test PRIVATE -UNDEBUG)
    add_test(NAME linux_keyboard_backlight COMMAND trailmate_linux_keyboard_backlight_test)
    target_link_libraries(trailmate_linux_device_options_test PRIVATE trailmate_linux_device_options)
    add_test(NAME linux_device_options COMMAND trailmate_linux_device_options_test
        "${TRAIL_MATE_REPO_ROOT}/boards/t_display_cm0/device.conf")
    include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateLinuxBluez.cmake")
    add_executable(trailmate_linux_phone_gatt_session_test tests/linux_phone_gatt_session_test.cpp)
    add_executable(trailmate_linux_phone_dispatch_queue_test tests/linux_phone_dispatch_queue_test.cpp)
    target_include_directories(trailmate_linux_phone_dispatch_queue_test PRIVATE
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include")
    target_compile_features(trailmate_linux_phone_dispatch_queue_test PRIVATE cxx_std_17)
    target_compile_options(trailmate_linux_phone_dispatch_queue_test PRIVATE -UNDEBUG)
    add_test(NAME linux_phone_dispatch_queue COMMAND trailmate_linux_phone_dispatch_queue_test)
    set_tests_properties(linux_phone_dispatch_queue PROPERTIES TIMEOUT 15)
    target_include_directories(trailmate_linux_phone_gatt_session_test PRIVATE
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include")
    target_compile_features(trailmate_linux_phone_gatt_session_test PRIVATE cxx_std_17)
    target_compile_options(trailmate_linux_phone_gatt_session_test PRIVATE -UNDEBUG)
    add_test(NAME linux_phone_gatt_session COMMAND trailmate_linux_phone_gatt_session_test)
    trailmate_add_linux_bluez()
    add_executable(trailmate_linux_bluez_selection_test tests/linux_bluez_selection_test.cpp)
    target_link_libraries(trailmate_linux_bluez_selection_test PRIVATE trailmate_linux_bluez)
    target_compile_options(trailmate_linux_bluez_selection_test PRIVATE -UNDEBUG)
    add_test(NAME linux_bluez_selection COMMAND trailmate_linux_bluez_selection_test)
    get_target_property(bluez_with_gio trailmate_linux_bluez TRAIL_MATE_BLUEZ_WITH_GIO)
    if(bluez_with_gio)
        add_executable(trailmate_linux_bluez_pairing_agent_test tests/linux_bluez_pairing_agent_test.cpp)
        target_include_directories(trailmate_linux_bluez_pairing_agent_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux")
        target_link_libraries(trailmate_linux_bluez_pairing_agent_test PRIVATE trailmate_linux_bluez PkgConfig::TRAIL_MATE_BLUEZ_GIO)
        target_compile_definitions(trailmate_linux_bluez_pairing_agent_test PRIVATE TRAIL_MATE_BLUEZ_GIO=1)
        target_compile_options(trailmate_linux_bluez_pairing_agent_test PRIVATE -UNDEBUG)
        add_test(NAME linux_bluez_pairing_agent COMMAND trailmate_linux_bluez_pairing_agent_test)
        set_tests_properties(linux_bluez_pairing_agent PROPERTIES TIMEOUT 30)
        add_executable(trailmate_linux_bluez_phone_gatt_test tests/linux_bluez_phone_gatt_test.cpp)
        target_link_libraries(trailmate_linux_bluez_phone_gatt_test PRIVATE trailmate_linux_bluez PkgConfig::TRAIL_MATE_BLUEZ_GIO)
        target_compile_options(trailmate_linux_bluez_phone_gatt_test PRIVATE -UNDEBUG)
        add_test(NAME linux_bluez_phone_gatt COMMAND trailmate_linux_bluez_phone_gatt_test)
        set_tests_properties(linux_bluez_phone_gatt PROPERTIES TIMEOUT 30)
        add_executable(trailmate_linux_bluez_dbus_test tests/linux_bluez_dbus_test.cpp)
        target_link_libraries(trailmate_linux_bluez_dbus_test PRIVATE trailmate_linux_bluez PkgConfig::TRAIL_MATE_BLUEZ_GIO)
        target_compile_options(trailmate_linux_bluez_dbus_test PRIVATE -UNDEBUG)
        add_test(NAME linux_bluez_dbus COMMAND trailmate_linux_bluez_dbus_test)
        set_tests_properties(linux_bluez_dbus PROPERTIES TIMEOUT 15)
    endif()
endif()
