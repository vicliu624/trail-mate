cmake_minimum_required(VERSION 3.20)
project(bluez_initialization_recovery LANGUAGES CXX)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0)
add_executable(bluez_initialization_recovery test_recovery.cpp
    ../../platform/linux/common/src/platform/linux/bluez_radio_central.cpp)
target_compile_features(bluez_initialization_recovery PRIVATE cxx_std_17)
target_compile_definitions(bluez_initialization_recovery PRIVATE TRAIL_MATE_RADIO_BLUEZ_GIO)
target_include_directories(bluez_initialization_recovery PRIVATE
    ../../platform/linux/common/include ../../modules/radio_aprs_contracts/include)
target_link_libraries(bluez_initialization_recovery PRIVATE PkgConfig::GIO)
