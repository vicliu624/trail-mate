cmake_minimum_required(VERSION 3.20)
project(esp_consumer_memory LANGUAGES C CXX)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
option(CONSUMER_NO_EXCEPTIONS "Build consumer without C++ exceptions" ON)
option(CONSUMER_SANITIZERS "Use ASan and UBSan" ON)
add_executable(esp_consumer_memory main.cpp
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_delivery_view.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_payload_view.cpp")
target_compile_features(esp_consumer_memory PRIVATE cxx_std_17)
target_include_directories(esp_consumer_memory PRIVATE
    "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include")
target_compile_options(esp_consumer_memory PRIVATE -Wall -Wextra -Werror -UNDEBUG)
if(CONSUMER_NO_EXCEPTIONS)
    target_compile_options(esp_consumer_memory PRIVATE -fno-exceptions)
endif()
if(CONSUMER_SANITIZERS)
    target_compile_options(esp_consumer_memory PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(esp_consumer_memory PRIVATE -fsanitize=address,undefined)
endif()
enable_testing()
add_test(NAME esp_consumer_memory_components COMMAND esp_consumer_memory)
option(CONSUMER_RESOURCE "Build complete resource/business consumer fault fixture" ON)

# Reuse the existing independent environment without editing its owned files.
# Complete current production methods are regenerated in this cache only.
if(NOT TARGET esp_envelope)
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../esp_peer_interop" peer_baseline EXCLUDE_FROM_ALL)
endif()
find_package(OpenSSL REQUIRED)
get_target_property(PEER_INPUT_SOURCES esp_envelope TRAIL_MATE_PEER_RUNTIME_SOURCES)
if(NOT PEER_INPUT_SOURCES)
    get_target_property(PEER_INPUT_SOURCES esp_envelope SOURCES)
endif()
get_target_property(PEER_SOURCE_DIR esp_envelope SOURCE_DIR)
get_target_property(PEER_BINARY_DIR esp_envelope BINARY_DIR)
set(PEER_SOURCES)
get_filename_component(PEER_MAIN "${PEER_SOURCE_DIR}/envelope.cpp" ABSOLUTE)
foreach(PEER_SOURCE IN LISTS PEER_INPUT_SOURCES)
    get_filename_component(PEER_ABSOLUTE "${PEER_SOURCE}" ABSOLUTE BASE_DIR "${PEER_SOURCE_DIR}")
    if(NOT PEER_ABSOLUTE STREQUAL PEER_MAIN)
        list(APPEND PEER_SOURCES "${PEER_ABSOLUTE}")
    endif()
endforeach()
add_executable(esp_consumer_actual actual.cpp ${PEER_SOURCES}
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_propagation_runtime.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_propagation_sync.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_delivery_view.cpp"
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_payload_view.cpp")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate.py"
    "${REPO}" "${CMAKE_CURRENT_BINARY_DIR}" "${PEER_BINARY_DIR}"
    COMMAND_ERROR_IS_FATAL ANY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/generate.py"
    "${CMAKE_CURRENT_LIST_DIR}/actual.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/main.cpp" "${PEER_MAIN}")
target_compile_features(esp_consumer_actual PRIVATE cxx_std_17)
target_compile_definitions(esp_consumer_actual PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_compile_definitions(esp_consumer_actual PRIVATE ESP_PLATFORM=1)
# The former hash-only PN diagnostic remains a preserved failure baseline.
# Final scoped PN custody runs use the complete G03 fixture below; do not
# compile its obsolete receipt ports into the current direct-entry probe.
target_compile_definitions(esp_consumer_actual PRIVATE G04_DIRECT_ONLY=1)
set_source_files_properties("${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp"
    PROPERTIES COMPILE_OPTIONS "-UESP_PLATFORM")
target_include_directories(esp_consumer_actual PRIVATE "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_CURRENT_BINARY_DIR}"
    "${PEER_BINARY_DIR}" "${REPO}/modules/core_chat/include"
    "${REPO}/modules/core_sys/include" "${REPO}/platform/esp/arduino_common/include")
target_link_libraries(esp_consumer_actual PRIVATE OpenSSL::Crypto)
target_link_options(esp_consumer_actual PRIVATE -rdynamic -Wl,--wrap=malloc -Wl,--wrap=free)
target_compile_options(esp_consumer_actual PRIVATE -UNDEBUG -fno-omit-frame-pointer)
if(CONSUMER_NO_EXCEPTIONS)
    target_compile_options(esp_consumer_actual PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>")
endif()
if(CONSUMER_SANITIZERS)
    target_compile_options(esp_consumer_actual PRIVATE -fsanitize=address,undefined)
    target_link_options(esp_consumer_actual PRIVATE -fsanitize=address,undefined)
endif()
if(CONSUMER_RESOURCE)
    find_package(SQLite3 REQUIRED)
    find_package(BZip2 REQUIRED)
    set(RESOURCE_BUILD "${CMAKE_CURRENT_BINARY_DIR}/resource_consumer")
    execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/generate_resource.py"
        "${REPO}" "${RESOURCE_BUILD}" "${PEER_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
    include("${RESOURCE_BUILD}/resource_sources.cmake")
    add_executable(esp_consumer_resource "${RESOURCE_BUILD}/incoming_fault.cpp"
        "${RESOURCE_BUILD}/fault_allocator.cpp" ${PEER_SOURCES} ${CONSUMER_RESOURCE_EXTRA})
    target_compile_features(esp_consumer_resource PRIVATE cxx_std_17)
    target_compile_definitions(esp_consumer_resource PRIVATE ESP_PLATFORM G03_RESOURCE_ENTRY
        TRAIL_MATE_HAS_OPENSSL=1 CHAT_SERVICE_EVENT_LOG_ENABLE=0)
    target_include_directories(esp_consumer_resource PRIVATE "${RESOURCE_BUILD}" "${CMAKE_CURRENT_LIST_DIR}"
        "${CMAKE_CURRENT_LIST_DIR}/../incoming_durability" "${CMAKE_CURRENT_LIST_DIR}/../resource_admission"
        "${REPO}/platform/esp/arduino_common/include"
        "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include" "${REPO}/platform/linux/common/include")
    target_compile_options(esp_consumer_resource PRIVATE -UNDEBUG -fno-omit-frame-pointer
        "$<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>" -fsanitize=address,undefined)
    target_link_options(esp_consumer_resource PRIVATE -rdynamic -fsanitize=address,undefined -Wl,--wrap=malloc -Wl,--wrap=free)
    target_link_libraries(esp_consumer_resource PRIVATE OpenSSL::Crypto SQLite::SQLite3 BZip2::BZip2)
    add_executable(esp_consumer_pn "${RESOURCE_BUILD}/pn_fault.cpp" "${RESOURCE_BUILD}/fault_allocator.cpp"
        ${PEER_SOURCES} ${CONSUMER_RESOURCE_EXTRA}
        "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_propagation_runtime.cpp"
        "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_propagation_sync.cpp")
    target_compile_features(esp_consumer_pn PRIVATE cxx_std_17)
    target_compile_definitions(esp_consumer_pn PRIVATE ESP_PLATFORM G03_RESOURCE_ENTRY
        TRAIL_MATE_HAS_OPENSSL=1 CHAT_SERVICE_EVENT_LOG_ENABLE=0)
    target_include_directories(esp_consumer_pn PRIVATE "${RESOURCE_BUILD}" "${CMAKE_CURRENT_LIST_DIR}"
        "${CMAKE_CURRENT_LIST_DIR}/../incoming_durability" "${CMAKE_CURRENT_LIST_DIR}/../resource_admission"
        "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include" "${REPO}/platform/linux/common/include"
        "${REPO}/platform/esp/arduino_common/include")
    target_compile_options(esp_consumer_pn PRIVATE -UNDEBUG -fno-omit-frame-pointer
        "$<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>" -fsanitize=address,undefined)
    target_link_options(esp_consumer_pn PRIVATE -rdynamic -fsanitize=address,undefined -Wl,--wrap=malloc -Wl,--wrap=free)
    target_link_libraries(esp_consumer_pn PRIVATE OpenSSL::Crypto SQLite::SQLite3 BZip2::BZip2)
endif()
set(ED "${REPO}/modules/core_chat/src/infra/meshcore/crypto/ed25519")
add_executable(consumer_linux_legacy legacy.cpp
    "${REPO}/modules/core_chat/src/infra/lxmf/lxmf_wire.cpp"
    "${REPO}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp"
    "${ED}/keypair.c" "${ED}/sign.c" "${ED}/verify.c" "${ED}/sha512.c" "${ED}/ge.c" "${ED}/fe.c" "${ED}/sc.c")
target_compile_features(consumer_linux_legacy PRIVATE cxx_std_17)
target_compile_definitions(consumer_linux_legacy PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(consumer_linux_legacy PRIVATE "${REPO}/modules/core_chat/include" "${REPO}/modules/core_sys/include")
target_compile_options(consumer_linux_legacy PRIVATE -UNDEBUG "$<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>"
    -fno-omit-frame-pointer -fsanitize=address,undefined)
target_link_options(consumer_linux_legacy PRIVATE -fsanitize=address,undefined)
target_link_libraries(consumer_linux_legacy PRIVATE OpenSSL::Crypto)
