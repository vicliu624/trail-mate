cmake_minimum_required(VERSION 3.20)
project(linux_aprs_runtime_tests LANGUAGES CXX)
enable_testing()
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
find_package(Threads REQUIRED)
set(vendor "${REPO}/third_party/aprs_weave")
add_executable(linux_aprs_runtime_test test_runtime.cpp test_suspend.cpp test_maintenance.cpp test_message_pages.cpp test_projection_budget.cpp
    "${REPO}/platform/linux/common/src/platform/linux/aprs_runtime.cpp"
    "${REPO}/platform/linux/common/src/platform/linux/aprs_sleep_monitor.cpp"
    "${REPO}/platform/linux/common/src/platform/linux/aprs_file_store.cpp"
    "${REPO}/platform/linux/common/src/platform/linux/bluez_radio_central.cpp"
    "${REPO}/modules/radio_uvk10pro/src/k10_adapter.cpp"
    "${REPO}/modules/core_aprs/src/service.cpp")
foreach(name IN ITEMS protocol rf_frame rf_encode position mice weather report symbols beacon symbol_art)
    target_sources(linux_aprs_runtime_test PRIVATE "${vendor}/src/protocol/${name}.cpp")
endforeach()
target_sources(linux_aprs_runtime_test PRIVATE "${vendor}/src/services/beacon_schedule.cpp")
target_include_directories(linux_aprs_runtime_test PRIVATE "${REPO}/platform/linux/common/include" "${REPO}/modules/radio_uvk10pro/include" "${REPO}/modules/core_aprs/include" "${REPO}/modules/radio_aprs_contracts/include" "${vendor}/include")
target_compile_features(linux_aprs_runtime_test PRIVATE cxx_std_20)
target_compile_definitions(linux_aprs_runtime_test PRIVATE TRAIL_MATE_APRS_RUNTIME_TESTING=1)
target_link_libraries(linux_aprs_runtime_test PRIVATE Threads::Threads)
if(MSVC)
    target_compile_options(linux_aprs_runtime_test PRIVATE /UNDEBUG /Zc:__cplusplus)
else()
    target_compile_options(linux_aprs_runtime_test PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME linux_aprs_runtime COMMAND linux_aprs_runtime_test "${CMAKE_CURRENT_BINARY_DIR}")

add_executable(aprs_model_projection_test test_model_projection.cpp)
target_include_directories(aprs_model_projection_test PRIVATE "${REPO}/platform/linux/common/include"
    "${REPO}/modules/core_aprs/include" "${REPO}/modules/radio_aprs_contracts/include")
target_compile_features(aprs_model_projection_test PRIVATE cxx_std_17)
add_test(NAME aprs_model_projection COMMAND aprs_model_projection_test)
