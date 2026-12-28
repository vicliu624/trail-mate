cmake_minimum_required(VERSION 3.20)
project(theme_compact LANGUAGES C CXX)
set(LVGL_DIR "" CACHE PATH "LVGL 9.4")
set(PAIRS "" CACHE PATH "Signed profile releases")
add_custom_target(compact_parity)
get_filename_component(repo "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(shared "${repo}/modules/ui_shared/src/ui")
set(ux "${repo}/modules/ui_lvgl_ux_packs")
set(rt "${repo}/platform/esp/arduino_common/src/ui/runtime")
set(cell "${repo}/tests/a7682e_cellular_ui")
set(mono "${repo}/modules/ui_mono/src/screens/screen_240x320")
set(verify "${repo}/modules/core_chat/src/infra/meshcore/crypto/ed25519")
file(GLOB_RECURSE gl_sources CONFIGURE_DEPENDS "${LVGL_DIR}/src/*.c")
foreach(mode color paper)
    add_library(gl_${mode} STATIC ${gl_sources})
    target_include_directories(gl_${mode} PUBLIC "${LVGL_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(gl_${mode} PUBLIC LV_CONF_INCLUDE_SIMPLE)
endforeach()

target_compile_definitions(gl_paper PUBLIC ARDUINO_T_DECK_PRO=1)
set_source_files_properties("${LVGL_DIR}/src/font/lv_font_montserrat_10.c" "${shared}/widgets/map/poi_overlay.cpp"
    PROPERTIES COMPILE_DEFINITIONS "LV_FONT_MONTSERRAT_10=1")
target_sources(gl_paper PRIVATE "${shared}/tdeck_pro/font/tdeck_pro_unifont_16.c"
    "${shared}/tdeck_pro/text_font.cpp")
target_include_directories(gl_paper PRIVATE "${repo}/modules/ui_shared/include")
add_library(signature STATIC "${verify}/fe.c" "${verify}/ge.c" "${verify}/sc.c"
    "${verify}/sha512.c" "${verify}/verify.c")
find_package(PNG REQUIRED)
function(engine profile gl)
    add_library(engine_${profile} STATIC runtime_fixture.cpp "${rt}/theme_runtime.cpp")
    target_compile_features(engine_${profile} PUBLIC cxx_std_17)
    target_include_directories(engine_${profile} PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}" "${PAIRS}/${profile}" "${rt}" "${repo}/tests/theme_integration"
        "${repo}/platform/esp/arduino_common/include" "${repo}/platform/esp/idf_common/include"
        "${repo}/modules/ui_shared/include" "${repo}/modules/core_chat/include"
        "${repo}/modules/core_sys/include" "${repo}/modules/ui_presentation/include")
    target_link_libraries(engine_${profile} PUBLIC gl_${gl} mbedcrypto signature PNG::PNG)
    target_compile_definitions(engine_${profile} PUBLIC TRAIL_MATE_THEME_RUNTIME=1 ${ARGN})
    target_compile_options(engine_${profile} PUBLIC -UNDEBUG -ffunction-sections -fdata-sections)
    target_link_options(engine_${profile} PUBLIC -Wl,--gc-sections)
    foreach(name open fopen lv_image_set_src lv_obj_init_draw_rect_dsc lv_obj_init_draw_label_dsc
                 lv_obj_init_draw_arc_dsc lv_obj_init_draw_line_dsc)
        target_link_options(engine_${profile} PUBLIC "-Wl,--wrap=${name}")
    endforeach()
endfunction()

set(watch twatch_compact)
set(phone tdeck_pro_240x320_a7682e)
set(pcm tdeck_pro_240x320_pcm512a)
engine(${watch} color ARDUINO_T_WATCH_S3=1)
engine(${phone} paper TRAIL_MATE_TDECK_PRO_A7682E=1)
engine(${pcm} paper TRAIL_MATE_TDECK_PRO_PCM512A=1)

file(GLOB cellular_sources CONFIGURE_DEPENDS "${mono}/cellular*.cpp")
add_executable(cellular cellular.cpp ${cellular_sources})
add_executable(launcher launcher.cpp "${shared}/tdeck_pro/text_shell.cpp")
add_executable(pcm_launcher pcm_launcher.cpp "${shared}/tdeck_pro/text_shell.cpp")
foreach(target launcher pcm_launcher cellular)
    target_sources(${target} PRIVATE "${cell}/stubs/ui_runtime.cpp" "${shared}/components/bottom_bar.cpp")
    target_include_directories(${target} BEFORE PRIVATE "${cell}/stubs" "${repo}/modules/ui_mono/include")
    target_include_directories(${target} SYSTEM PRIVATE "${cell}")
    if(target STREQUAL "pcm_launcher")
        target_link_libraries(${target} PRIVATE engine_${pcm})
    else()
        target_link_libraries(${target} PRIVATE engine_${phone})
    endif()
endforeach()

file(GLOB ui_modules LIST_DIRECTORIES true "${repo}/modules/*/include")
file(GLOB mono_sources CONFIGURE_DEPENDS "${mono}/*.cpp")
list(REMOVE_ITEM mono_sources ${cellular_sources} "${mono}/settings_page.cpp" "${mono}/extensions_page.cpp")
set(web "${repo}/tools/web_simulator")
# Reuse the simulator's deterministic device, radio, map and storage services.
# Its color UI and web display driver never enter these portrait executables.
set(EMSCRIPTEN ON)
set(LVGL_SOURCE_DIR "${LVGL_DIR}" CACHE PATH "" FORCE)
set(NANOPB_SOURCE_DIR "${repo}/modules/core_chat/third_party/nanopb" CACHE PATH "" FORCE)
add_subdirectory("${web}" simulator EXCLUDE_FROM_ALL)
get_target_property(app_sources trailmate_tdeck SOURCES)
get_target_property(headers trailmate_tdeck INCLUDE_DIRECTORIES)
add_library(mono_services STATIC "${repo}/tests/theme_tools/host_services.cpp"
    "${repo}/modules/core_chat/src/delivery/chat_delivery_read_model.cpp"
    "${repo}/modules/chat_presentation_adapters/src/chat_message_mapper.cpp"
    "${shared}/widgets/map/poi_overlay.cpp"
    "${shared}/page/page_profile.cpp"
    "${shared}/team_presentation/team_rich_payload_projector.cpp"
    "${shared}/presentation_sources/chat_presentation_source.cpp"
    "${shared}/presentation_sources/runtime_chat_action_sink.cpp"
    "${shared}/presentation_sources/team_chat_action_sink.cpp"
    "${repo}/modules/ui_presentation/src/chat/chat_workspace_model.cpp"
    "${repo}/modules/chat_presentation_adapters/src/chat_conversation_mapper.cpp")
foreach(input IN LISTS app_sources)
    if(NOT IS_ABSOLUTE "${input}")
        set(input "${web}/${input}")
    endif()
    if(input MATCHES "/(native_.*|wireless_companion_runtime|preview_p4_dashboard|preview_controls|preview_music|preview_agenda)[.]cpp$")
        continue()
    endif()
    if(NOT input MATCHES "/(preview_[^/]+|chat_protocol_support|runtime_paths|map_viewport|team_ui_store_runtime|time_runtime|font_utils|memory_profile)[.]cpp$|/(core_sys|core_chat|core_team|core_gps|ui_presentation|ui_map_runtime|presentation_sources|screens/team|team_presence|team_actions)/")
        continue()
    endif()
    get_source_file_property(flags "${input}" TARGET_DIRECTORY trailmate_tdeck COMPILE_DEFINITIONS)
    if(flags)
        set_source_files_properties("${input}" PROPERTIES COMPILE_DEFINITIONS "${flags}")
    endif()
    target_sources(mono_services PRIVATE "${input}")
endforeach()
target_compile_features(mono_services PRIVATE cxx_std_17)
target_compile_options(mono_services PRIVATE -UNDEBUG -ffunction-sections -fdata-sections)
target_compile_definitions(mono_services PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22 TRAIL_MATE_THEME_RUNTIME=1)
target_include_directories(mono_services PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${repo}/tests/theme_tools" ${headers} ${ui_modules})
target_link_libraries(mono_services PUBLIC gl_paper tmap::tmap)
foreach(profile ${phone} ${pcm})
    set(target mono_${profile})
    add_executable(${target} mono.cpp mono_ports.cpp mono_settings.cpp mono_extensions.cpp ${mono_sources} "${shared}/components/bottom_bar.cpp"
        "${ux}/tests/touch_editor/test_support.cpp")
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" ${ui_modules}
        "${repo}/platform/shared/include" "${repo}/modules/core_chat/generated"
        "${repo}/modules/core_chat/third_party/nanopb" "${mono}")
    target_compile_definitions(${target} PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
    target_compile_options(${target} PRIVATE -fno-elide-constructors)
    target_link_libraries(${target} PRIVATE engine_${profile} mono_services)
    foreach(name 7preview 15selection_label 12layout_label)
        target_link_options(${target} PRIVATE "-Wl,--wrap=_ZN2ui4skin${name}Ev")
    endforeach()
    add_dependencies(compact_parity ${target})
endforeach()

file(GLOB watch_chat CONFIGURE_DEPENDS "${shared}/screens/chat_watch/*.cpp")
add_executable(watch watch.cpp ${watch_chat} "${ux}/tests/touch_editor/test_support.cpp"
    "${repo}/modules/chat_presentation_adapters/src/chat_conversation_mapper.cpp")
target_compile_definitions(watch PRIVATE TRAIL_MATE_WATCH_MORSE_PDM_SCK=1 TRAIL_MATE_WATCH_MORSE_PDM_DATA=2)
target_include_directories(watch PRIVATE "${repo}/tests/chat_compose/watch_fakes" "${repo}/platform/linux/common/include"
    "${repo}/modules/chat_presentation_adapters/include")
target_link_libraries(watch PRIVATE engine_${watch})
add_dependencies(compact_parity watch launcher pcm_launcher cellular)

engine(tdeck_full color ARDUINO_T_DECK=1)
engine(pager_compact_sx1262 color ARDUINO_T_LORA_PAGER=1)
engine(pager_compact_lr1121 color ARDUINO_T_LORA_PAGER=1 ARDUINO_LILYGO_LORA_LR1121=1)
engine(tab5_touch color TRAIL_MATE_ESP_BOARD_TAB5=1)
engine(p4_tft_touch color TRAIL_MATE_ESP_BOARD_T_DISPLAY_P4=1 CONFIG_TRAIL_MATE_T_DISPLAY_P4_PANEL_HI8561=1)
engine(p4_amoled_touch color TRAIL_MATE_ESP_BOARD_T_DISPLAY_P4=1)
foreach(profile ${watch} ${phone} ${pcm} tdeck_full pager_compact_sx1262 pager_compact_lr1121 tab5_touch p4_tft_touch p4_amoled_touch)
    set(target shell_${profile})
    add_executable(${target} shell.cpp "${shared}/ui_boot.cpp" "${shared}/watch_face.cpp"
        "${shared}/assets/logo.c" "${shared}/assets/alert.c"
        "${shared}/components/screen_saver_overlay.cpp"
        "${shared}/widgets/ble_pairing_popup.cpp" "${shared}/widgets/system_notification.cpp"
        "${shared}/widgets/busy_overlay.cpp" "${shared}/widgets/foreground_operation_overlay.cpp"
        "${shared}/widgets/progress_overlay_presenter.cpp" "${shared}/widgets/text_candidate_picker.cpp"
        "${shared}/widgets/text_candidate_data.cpp" "${shared}/widgets/ime/ime_widget.cpp"
        "${shared}/widgets/ime/pinyin_ime.cpp" "${shared}/widgets/ime/ime_input_mode_descriptor.cpp"
        "${shared}/widgets/toast/toast_widget.cpp"
        "${shared}/page/page_profile.cpp" "${ux}/tests/touch_editor/test_support.cpp"
        "${ux}/src/common/touch_text_editor.cpp" "${ux}/src/common/input_layout.cpp"
        "${ux}/src/packs/deck_touch_ux_pack.cpp" "${ux}/src/ux/screen_registry.cpp"
        "${ux}/src/ux/input_binding_set.cpp" "${repo}/modules/ui_presentation/src/page/page_manifest.cpp")
    target_compile_definitions(${target} PRIVATE UI_SHARED_TOUCH_IME_ENABLED=1)
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${shared}" "${repo}/modules/ui_shared/include" "${ux}/include" "${repo}/modules/ui_lvgl_core/include"
        "${repo}/platform/linux/common/include" "${ux}/tests/touch_editor/stubs")
    target_link_libraries(${target} PRIVATE engine_${profile})
    add_dependencies(compact_parity ${target})
endforeach()

file(GLOB shared_settings CONFIGURE_DEPENDS "${shared}/screens/settings/*.cpp")
list(REMOVE_ITEM shared_settings "${shared}/screens/settings/settings_page_components.cpp")
foreach(profile ${phone} ${pcm})
    set(target settings_${profile})
    add_executable(${target} shared_settings.cpp settings_ports.cpp mono_ports.cpp ${shared_settings}
        "${shared}/components/info_card.cpp" "${shared}/components/page_layout.cpp" "${shared}/components/bottom_bar.cpp"
        "${shared}/components/page_navigation.cpp" "${shared}/components/widget_styles.cpp"
        "${shared}/widgets/ime/ime_widget.cpp" "${shared}/widgets/ime/pinyin_ime.cpp"
        "${shared}/widgets/ime/ime_input_mode_descriptor.cpp" "${shared}/formatters.cpp"
        "${ux}/src/common/input_layout.cpp" "${ux}/src/common/touch_text_editor.cpp"
        "${ux}/tests/touch_editor/test_support.cpp" "${shared}/components/dialog_frame.cpp"
        "${shared}/widgets/top_bar.cpp" "${shared}/widgets/top_bar_power_presenter.cpp"
        "${shared}/widgets/text_candidate_data.cpp" "${shared}/widgets/text_candidate_picker.cpp"
        "${repo}/platform/linux/common/src/platform/ui/firmware_update_runtime.cpp")
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${shared}/screens/settings"
        ${headers} ${ui_modules})
    target_compile_definitions(${target} PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
    target_link_libraries(${target} PRIVATE engine_${profile} mono_services)
    add_dependencies(compact_parity ${target})
endforeach()
