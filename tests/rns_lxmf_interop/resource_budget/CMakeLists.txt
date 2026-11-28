cmake_minimum_required(VERSION 3.20)
project(resource_budget LANGUAGES CXX)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
add_executable(resource_budget main.cpp
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_resource_runtime.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_link_manager.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_link_runtime.cpp")
target_include_directories(resource_budget PRIVATE "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include")
target_compile_features(resource_budget PRIVATE cxx_std_17)
target_compile_options(resource_budget PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(resource_budget PRIVATE -fsanitize=address,undefined)
