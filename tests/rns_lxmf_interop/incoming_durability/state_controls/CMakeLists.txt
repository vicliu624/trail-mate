cmake_minimum_required(VERSION 3.20)
project(incoming_state_controls LANGUAGES CXX)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)
add_executable(incoming_state_controls main.cpp heap_port.cpp
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_propagation_runtime.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_propagation_sync.cpp")
target_compile_features(incoming_state_controls PRIVATE cxx_std_17)
target_compile_definitions(incoming_state_controls PRIVATE ESP_PLATFORM)
target_include_directories(incoming_state_controls PRIVATE "${REPO}/modules/core_chat/include"
    "${REPO}/modules/core_sys/include" "${CMAKE_CURRENT_LIST_DIR}/../../resource_admission")
target_compile_options(incoming_state_controls PRIVATE -UNDEBUG -fno-omit-frame-pointer -fsanitize=address,undefined)
target_link_options(incoming_state_controls PRIVATE -fsanitize=address,undefined)
