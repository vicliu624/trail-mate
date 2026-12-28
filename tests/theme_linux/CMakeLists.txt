cmake_minimum_required(VERSION 3.16)
project(trailmate_theme_check LANGUAGES CXX)
include(../../cmake/TrailMateLinuxThemes.cmake)
enable_testing()
add_executable(check-theme-library check.cpp)
target_link_libraries(check-theme-library PRIVATE trailmate_linux_themes)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME linux_theme_lifecycle
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/lifecycle.py"
            "$<TARGET_FILE:trailmate-theme>" "${THEME_TEST_MEDIA}")
