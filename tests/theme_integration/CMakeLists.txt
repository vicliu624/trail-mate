cmake_minimum_required(VERSION 3.20)
project(theme_integration LANGUAGES C CXX)
get_filename_component(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h" CACHE FILEPATH "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)
add_subdirectory("${LVGL_DIR}" lvgl EXCLUDE_FROM_ALL)

set(RUNTIME "${REPO}/platform/esp/arduino_common/src/ui/runtime")
add_executable(theme_integration test_runtime.cpp "${RUNTIME}/theme_runtime.cpp")
set(VERIFY_DIR "${REPO}/modules/core_chat/src/infra/meshcore/crypto/ed25519")
add_library(theme_ed25519 STATIC "${VERIFY_DIR}/fe.c" "${VERIFY_DIR}/ge.c" "${VERIFY_DIR}/sc.c"
    "${VERIFY_DIR}/sha512.c" "${VERIFY_DIR}/verify.c")
target_compile_features(theme_integration PRIVATE cxx_std_17)
target_compile_definitions(theme_integration PRIVATE TRAIL_MATE_THEME_RUNTIME=1)
target_include_directories(theme_integration PRIVATE "${CMAKE_BINARY_DIR}" "${RUNTIME}"
    "${REPO}/platform/esp/arduino_common/include" "${REPO}/platform/esp/idf_common/include"
    "${REPO}/modules/ui_shared/include" "${REPO}/modules/core_chat/include")
target_link_libraries(theme_integration PRIVATE lvgl mbedcrypto theme_ed25519)
target_compile_options(theme_integration PRIVATE -UNDEBUG -Wall -Wextra -Werror)
foreach(name open lv_image_set_src lv_obj_init_draw_rect_dsc lv_obj_init_draw_label_dsc
             lv_obj_init_draw_arc_dsc lv_obj_init_draw_line_dsc)
    target_link_options(theme_integration PRIVATE "-Wl,--wrap=${name}")
endforeach()
