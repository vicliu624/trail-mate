cmake_minimum_required(VERSION 3.16)
project(peer_discovery LANGUAGES CXX)
enable_testing()
get_filename_component(MODULES "${CMAKE_CURRENT_LIST_DIR}/../../modules" ABSOLUTE)
add_executable(peer_discovery test_discovery.cpp)
target_compile_features(peer_discovery PRIVATE cxx_std_17)
target_compile_definitions(peer_discovery PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
target_include_directories(peer_discovery PRIVATE
    "${MODULES}/core_chat/include"
    "${MODULES}/core_sys/include"
    "${MODULES}/core_gps/include")
if(MSVC)
    target_compile_options(peer_discovery PRIVATE /UNDEBUG)
else()
    target_compile_options(peer_discovery PRIVATE -UNDEBUG)
endif()
add_test(NAME peer_discovery COMMAND peer_discovery)
