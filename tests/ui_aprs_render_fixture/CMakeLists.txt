cmake_minimum_required(VERSION 3.20)
project(aprs_ui_render_fixture LANGUAGES CXX)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "This fixture generator targets the Linux UI store")
endif()
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
add_executable(aprs_ui_render_fixture seed_store.cpp
    "${REPO}/platform/linux/common/src/platform/linux/aprs_file_store.cpp")
target_include_directories(aprs_ui_render_fixture PRIVATE
    "${REPO}/platform/linux/common/include" "${REPO}/modules/core_aprs/include"
    "${REPO}/modules/radio_aprs_contracts/include")
target_compile_features(aprs_ui_render_fixture PRIVATE cxx_std_17)
