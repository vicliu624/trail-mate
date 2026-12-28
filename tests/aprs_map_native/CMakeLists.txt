cmake_minimum_required(VERSION 3.20)
project(aprs_map_native LANGUAGES C CXX)
enable_testing()
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(LV_BUILD_CONF_DIR "${REPO}/platform/linux/common/include" CACHE PATH "" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
add_subdirectory("${REPO}/managed_components/lvgl__lvgl" lvgl EXCLUDE_FROM_ALL)
add_executable(aprs_map_native_test test_map.cpp
    "${REPO}/modules/ui_aprs_runtime/src/map_layer.cpp"
    "${REPO}/third_party/aprs_weave/src/protocol/symbol_art.cpp"
    "${REPO}/third_party/aprs_weave/src/protocol/symbols.cpp")
target_compile_features(aprs_map_native_test PRIVATE cxx_std_20)
target_compile_definitions(aprs_map_native_test PRIVATE TRAIL_MATE_LINUX_APRS=1)
target_include_directories(aprs_map_native_test PRIVATE
    "${REPO}/modules/core_aprs/include" "${REPO}/modules/ui_presentation/include"
    "${REPO}/modules/ui_aprs_runtime/include" "${REPO}/modules/core_sys/include"
    "${REPO}/modules/radio_aprs_contracts/include" "${REPO}/third_party/aprs_weave/include")
target_link_libraries(aprs_map_native_test PRIVATE lvgl)
if(MSVC)
    target_compile_options(aprs_map_native_test PRIVATE /UNDEBUG)
else()
    target_compile_options(aprs_map_native_test PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME aprs_map_native COMMAND aprs_map_native_test)
