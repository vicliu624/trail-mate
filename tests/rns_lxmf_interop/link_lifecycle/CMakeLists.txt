cmake_minimum_required(VERSION 3.20)
project(link_lifecycle LANGUAGES CXX)
enable_testing()
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(ADAPTER "${REPO}/platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ADAPTER}" "${CMAKE_CURRENT_LIST_DIR}/generate.py"
    "${CMAKE_CURRENT_LIST_DIR}/lifecycle.cpp" "${REPO}/tests/rns_lxmf_interop/reference_link_lifecycle.py"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_link_runtime.cpp")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py" "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
add_executable(link_lifecycle lifecycle.cpp
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_link_manager.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_link_runtime.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_resource_runtime.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_delivery_attempt_ledger.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/lxst_call_state_machine.cpp")
target_include_directories(link_lifecycle PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include")
target_compile_features(link_lifecycle PRIVATE cxx_std_17)
target_compile_options(link_lifecycle PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(link_lifecycle PRIVATE -fsanitize=address,undefined)
add_test(NAME link_lifecycle COMMAND link_lifecycle)
