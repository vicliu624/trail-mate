cmake_minimum_required(VERSION 3.20)
project(ui_aprs_compile LANGUAGES CXX)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
add_library(ui_aprs_compile OBJECT "${REPO}/modules/ui_aprs_runtime/src/pages.cpp")
target_sources(ui_aprs_compile PRIVATE "${REPO}/modules/ui_aprs_runtime/src/chat_adapter.cpp")
target_sources(ui_aprs_compile PRIVATE "${REPO}/modules/ui_aprs_runtime/src/map_layer.cpp")
target_compile_features(ui_aprs_compile PRIVATE cxx_std_20)
target_compile_definitions(ui_aprs_compile PRIVATE TRAIL_MATE_LINUX_APRS=1 LV_CONF_INCLUDE_SIMPLE=1 LV_KCONFIG_IGNORE=1)
target_include_directories(ui_aprs_compile PRIVATE
    "${REPO}/modules/chat_presentation_adapters/include"
    "${REPO}/modules/ui_aprs_runtime/include" "${REPO}/modules/ui_shared/include"
    "${REPO}/modules/ui_lvgl_core/include" "${REPO}/modules/core_aprs/include"
    "${REPO}/modules/core_chat/include" "${REPO}/modules/ui_presentation/include"
    "${REPO}/third_party/aprs_weave/include"
    "${REPO}/modules/core_sys/include" "${REPO}/modules/radio_aprs_contracts/include"
    "${REPO}/platform/linux/common/include" "${REPO}/managed_components/lvgl__lvgl")
