cmake_minimum_required(VERSION 3.16)
project(node_observations LANGUAGES CXX)
enable_testing()
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
add_library(contact_store STATIC
    "${REPO}/modules/core_chat/src/infra/mesh_peer_directory_core.cpp"
    "${REPO}/modules/core_chat/src/usecase/contact_service.cpp"
    "${REPO}/modules/core_sys/src/sys/clock.cpp")
target_compile_features(contact_store PUBLIC cxx_std_17)
target_include_directories(contact_store PUBLIC
    "${REPO}/modules/core_chat/include"
    "${REPO}/modules/core_team/include"
    "${REPO}/modules/core_sys/include")

# Compile the actual ESP event types. No FreeRTOS queue runs in this host test.
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/freertos")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/freertos/FreeRTOS.h" [=[
#pragma once
using QueueHandle_t = void*;
using BaseType_t = int;
constexpr unsigned portMAX_DELAY = ~0U;
constexpr int pdPASS = 1;
unsigned pdMS_TO_TICKS(unsigned);
QueueHandle_t xQueueCreate(unsigned, unsigned);
int xQueueSend(QueueHandle_t, const void*, unsigned);
int xQueueReceive(QueueHandle_t, void*, unsigned);
unsigned uxQueueMessagesWaiting(QueueHandle_t);
void vQueueDelete(QueueHandle_t);
]=])
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/freertos/queue.h" "")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/freertos/semphr.h" "")
foreach(platform IN ITEMS linux esp)
    set(target node_observations_${platform})
    add_executable(${target} test_observations.cpp)
    target_link_libraries(${target} PRIVATE contact_store)
    if(platform STREQUAL "esp")
        target_compile_definitions(${target} PRIVATE TEST_ESP_EVENTS=1)
        target_include_directories(${target} PRIVATE
            "${CMAKE_CURRENT_BINARY_DIR}" "${REPO}/platform/esp/arduino_common/include")
    else()
        target_include_directories(${target} PRIVATE "${REPO}/platform/linux/common/include")
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /UNDEBUG)
    else()
        target_compile_options(${target} PRIVATE -UNDEBUG)
    endif()
    add_test(NAME ${target} COMMAND ${target})
endforeach()
