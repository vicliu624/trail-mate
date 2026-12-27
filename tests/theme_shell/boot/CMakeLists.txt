cmake_minimum_required(VERSION 3.20)
project(theme_splash LANGUAGES C CXX)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(host "${root}/tests/theme_integration")
add_subdirectory("${host}" fixture EXCLUDE_FROM_ALL)
add_executable(test_boot test_boot.cpp
    "${root}/modules/ui_shared/src/ui/ui_boot.cpp"
    "${root}/platform/esp/arduino_common/src/ui/runtime/theme_runtime.cpp")
target_include_directories(test_boot PRIVATE "${host}")
# Keep the production linker wraps and LVGL options identical to the storage harness.
foreach(prop INCLUDE_DIRECTORIES COMPILE_FEATURES COMPILE_DEFINITIONS COMPILE_OPTIONS LINK_LIBRARIES LINK_OPTIONS)
    get_target_property(settings theme_integration ${prop})
    set_property(TARGET test_boot APPEND PROPERTY ${prop} "${settings}")
endforeach()
