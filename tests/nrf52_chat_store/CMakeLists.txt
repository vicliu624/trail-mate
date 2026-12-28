cmake_minimum_required(VERSION 3.20)
project(nrf52_chat_store LANGUAGES CXX)
enable_testing()

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
set(NRF ${ROOT}/platform/nrf52/arduino_common)
add_executable(nrf52_chat_store_test
    test_internal_fs_store.cpp
    ${NRF}/src/chat/infra/store/internal_fs_store.cpp
    ${ROOT}/modules/core_sys/src/sys/clock.cpp)
target_compile_features(nrf52_chat_store_test PRIVATE cxx_std_17)
target_include_directories(nrf52_chat_store_test PRIVATE
    ports ${NRF}/include ${ROOT}/modules/core_chat/include ${ROOT}/modules/core_sys/include)
if(NOT MSVC)
    target_compile_options(nrf52_chat_store_test PRIVATE -UNDEBUG -Wall -Wextra -Werror)
endif()
add_test(NAME nrf52_chat_store COMMAND nrf52_chat_store_test)
