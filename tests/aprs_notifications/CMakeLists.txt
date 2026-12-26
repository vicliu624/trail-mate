cmake_minimum_required(VERSION 3.20)
project(aprs_notifications_tests LANGUAGES CXX)
enable_testing()
add_executable(aprs_notifications_test test_notifications.cpp)
target_compile_features(aprs_notifications_test PRIVATE cxx_std_17)
target_include_directories(aprs_notifications_test PRIVATE
    ../../platform/linux/common/include ../../modules/radio_aprs_contracts/include)
if(MSVC)
    target_compile_options(aprs_notifications_test PRIVATE /UNDEBUG)
else()
    target_compile_options(aprs_notifications_test PRIVATE -UNDEBUG -Wall -Wextra)
endif()
add_test(NAME aprs_notifications COMMAND aprs_notifications_test)

get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(vendor "${REPO}/third_party/aprs_weave")
add_executable(aprs_received_notifications_test test_receive.cpp
    "${REPO}/modules/core_aprs/src/service.cpp"
    "${REPO}/platform/linux/common/src/platform/linux/aprs_file_store.cpp"
    "${vendor}/src/services/beacon_schedule.cpp")
foreach(name IN ITEMS protocol rf_frame rf_encode position mice weather report symbols beacon symbol_art)
    target_sources(aprs_received_notifications_test PRIVATE "${vendor}/src/protocol/${name}.cpp")
endforeach()
target_compile_features(aprs_received_notifications_test PRIVATE cxx_std_20)
target_include_directories(aprs_received_notifications_test PRIVATE
    "${REPO}/platform/linux/common/include" "${REPO}/modules/radio_aprs_contracts/include"
    "${REPO}/modules/core_aprs/include" "${vendor}/include")
add_test(NAME aprs_received_notifications COMMAND aprs_received_notifications_test "${CMAKE_CURRENT_BINARY_DIR}")
