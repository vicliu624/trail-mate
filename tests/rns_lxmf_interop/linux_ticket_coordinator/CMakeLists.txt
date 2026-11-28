cmake_minimum_required(VERSION 3.20)
project(linux_ticket_coordinator LANGUAGES CXX)
find_package(SQLite3 REQUIRED)
find_package(Threads REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(PROVIDER "${ROOT}/platform/linux/common/src/chat/linux_sqlite_lxmf_tickets.cpp")
set(INPUTS "${CMAKE_CURRENT_LIST_FILE}" "${CMAKE_CURRENT_LIST_DIR}/probe.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/reference.py" "${CMAKE_CURRENT_LIST_DIR}/manifest.py"
    "${CMAKE_CURRENT_LIST_DIR}/README.md" "${PROVIDER}"
    "${ROOT}/modules/core_chat/include/chat/domain/lxmf_delivery_ticket.h"
    "${ROOT}/modules/core_chat/include/chat/ports/i_lxmf_ticket_provider.h"
    "${ROOT}/modules/core_chat/include/chat/infra/lxmf/lxmf_ticket_coordinator.h"
    "${ROOT}/platform/linux/common/include/chat/linux_sqlite_lxmf_tickets.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${INPUTS})
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/manifest.py"
    "${CMAKE_CURRENT_BINARY_DIR}/generation_manifest.json" "${ROOT}" ${INPUTS}
    COMMAND_ERROR_IS_FATAL ANY)
add_executable(f02_ticket_coordinator probe.cpp "${PROVIDER}")
target_compile_features(f02_ticket_coordinator PRIVATE cxx_std_17)
target_include_directories(f02_ticket_coordinator PRIVATE "${ROOT}/modules/core_chat/include"
    "${ROOT}/platform/linux/common/include")
target_compile_options(f02_ticket_coordinator PRIVATE -UNDEBUG -fsanitize=address,undefined
    -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie -fstack-usage)
target_link_options(f02_ticket_coordinator PRIVATE -fsanitize=address,undefined -no-pie)
target_link_libraries(f02_ticket_coordinator PRIVATE SQLite::SQLite3 Threads::Threads)
