cmake_minimum_required(VERSION 3.20)
project(link_capacity LANGUAGES CXX)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
enable_testing()
add_executable(link_capacity capacity_test.cpp
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_link_manager.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_link_runtime.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_resource_runtime.cpp")
target_include_directories(link_capacity PRIVATE "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include")
target_compile_features(link_capacity PRIVATE cxx_std_17)
target_compile_options(link_capacity PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(link_capacity PRIVATE -fsanitize=address,undefined)
add_test(NAME link_capacity COMMAND link_capacity)
