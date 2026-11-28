cmake_minimum_required(VERSION 3.20)
project(linux_ticket_ingress LANGUAGES CXX)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(INPUTS "${CMAKE_CURRENT_LIST_FILE}" "${CMAKE_CURRENT_LIST_DIR}/probe_fields.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/reference_fields.py" "${CMAKE_CURRENT_LIST_DIR}/manifest.py"
    "${CMAKE_CURRENT_LIST_DIR}/README.md"
    "${ROOT}/modules/core_chat/include/chat/domain/lxmf_delivery_ticket.h"
    "${ROOT}/modules/core_chat/include/chat/infra/lxmf/lxmf_delivery_ticket_fields.h"
    "${ROOT}/tests/rns_lxmf_interop/requirements-reference.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${INPUTS})
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/manifest.py"
    "${CMAKE_CURRENT_BINARY_DIR}/generation_manifest.json" "${ROOT}" ${INPUTS}
    COMMAND_ERROR_IS_FATAL ANY)
add_executable(f02_ticket_fields probe_fields.cpp)
target_compile_features(f02_ticket_fields PRIVATE cxx_std_17)
target_include_directories(f02_ticket_fields PRIVATE "${ROOT}/modules/core_chat/include"
    "${ROOT}/modules/core_sys/include")
target_compile_options(f02_ticket_fields PRIVATE -UNDEBUG -fsanitize=address,undefined
    -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie -fstack-usage)
target_link_options(f02_ticket_fields PRIVATE -fsanitize=address,undefined -no-pie)
