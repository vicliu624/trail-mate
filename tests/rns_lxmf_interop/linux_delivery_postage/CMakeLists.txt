cmake_minimum_required(VERSION 3.20)
project(linux_delivery_postage LANGUAGES C CXX)
find_package(OpenSSL REQUIRED)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(INPUTS "${CMAKE_CURRENT_LIST_FILE}" "${CMAKE_CURRENT_LIST_DIR}/probe_core.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/reference_core.py" "${CMAKE_CURRENT_LIST_DIR}/manifest.py"
    "${CMAKE_CURRENT_LIST_DIR}/README.md"
    "${ROOT}/modules/core_chat/include/chat/infra/lxmf/lxmf_stamp_work.h"
    "${ROOT}/modules/core_chat/include/chat/infra/lxmf/lxmf_stamp_target.h"
    "${ROOT}/platform/linux/common/include/chat/linux_postage_sha256.h"
    "${ROOT}/tests/rns_lxmf_interop/requirements-reference.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${INPUTS})
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/manifest.py"
    "${CMAKE_CURRENT_BINARY_DIR}/core_manifest.json" "${ROOT}" ${INPUTS}
    COMMAND_ERROR_IS_FATAL ANY)
add_executable(f02_postage_core probe_core.cpp)
target_compile_features(f02_postage_core PRIVATE cxx_std_17)
target_compile_definitions(f02_postage_core PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(f02_postage_core PRIVATE "${ROOT}/modules/core_chat/include"
    "${ROOT}/platform/linux/common/include")
target_compile_options(f02_postage_core PRIVATE -UNDEBUG -fno-exceptions -fno-rtti
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie -fstack-usage)
target_link_options(f02_postage_core PRIVATE -fsanitize=address,undefined -no-pie)
target_link_libraries(f02_postage_core PRIVATE OpenSSL::Crypto)

set(METADATA_SOURCES
    "${ROOT}/modules/core_chat/src/infra/lxmf/lxmf_wire.cpp"
    "${ROOT}/modules/core_chat/src/infra/reticulum/reticulum_wire.cpp"
    "${ROOT}/modules/core_chat/src/infra/lxmf/lxmf_peer_directory.cpp"
    "${ROOT}/modules/core_chat/src/infra/lxmf/lxmf_destination_registry.cpp"
    "${ROOT}/modules/core_chat/src/infra/mesh_peer_directory_core.cpp"
    "${ROOT}/platform/linux/common/src/platform/linux/peer_directory.cpp")
set(METADATA_INPUTS ${METADATA_SOURCES} "${CMAKE_CURRENT_LIST_DIR}/probe_metadata.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/reference_metadata.py")
file(GLOB_RECURSE METADATA_HEADERS "${ROOT}/modules/core_chat/include/*.h"
    "${ROOT}/modules/core_sys/include/*.h")
list(APPEND METADATA_INPUTS ${METADATA_HEADERS}
    "${ROOT}/platform/linux/common/include/platform/linux/peer_directory.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${METADATA_INPUTS})
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/manifest.py"
    "${CMAKE_CURRENT_BINARY_DIR}/metadata_manifest.json" "${ROOT}" ${INPUTS} ${METADATA_INPUTS}
    COMMAND_ERROR_IS_FATAL ANY)
find_package(Threads REQUIRED)
add_executable(f02_postage_metadata probe_metadata.cpp ${METADATA_SOURCES})
target_compile_features(f02_postage_metadata PRIVATE cxx_std_17)
target_compile_definitions(f02_postage_metadata PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(f02_postage_metadata PRIVATE "${ROOT}/modules/core_chat/include"
    "${ROOT}/modules/core_sys/include" "${ROOT}/platform/linux/common/include")
target_compile_options(f02_postage_metadata PRIVATE -UNDEBUG -ffunction-sections -fdata-sections
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie -fstack-usage)
target_link_options(f02_postage_metadata PRIVATE -fsanitize=address,undefined -no-pie -Wl,--gc-sections)
target_link_libraries(f02_postage_metadata PRIVATE OpenSSL::Crypto Threads::Threads)

add_executable(f02_postage_job probe_job.cpp)
target_compile_features(f02_postage_job PRIVATE cxx_std_17)
target_compile_definitions(f02_postage_job PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(f02_postage_job PRIVATE "${ROOT}/modules/core_chat/include"
    "${ROOT}/modules/core_sys/include" "${ROOT}/platform/linux/common/include"
    "${ROOT}/third_party/rweather_crypto")
target_compile_options(f02_postage_job PRIVATE -UNDEBUG -fno-exceptions -fno-rtti
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie -fstack-usage)
target_link_options(f02_postage_job PRIVATE -fsanitize=address,undefined -no-pie)
target_link_libraries(f02_postage_job PRIVATE OpenSSL::Crypto)

set(SOFTWARE_SHA_DIR "${ROOT}/third_party/rweather_crypto")
set(SOFTWARE_SHA_SOURCES "${SOFTWARE_SHA_DIR}/SHA256.cpp" "${SOFTWARE_SHA_DIR}/Hash.cpp" "${SOFTWARE_SHA_DIR}/Crypto.cpp")
file(GLOB_RECURSE SOFTWARE_SHA_HEADERS "${SOFTWARE_SHA_DIR}/*.h")
add_executable(f02_postage_core_software probe_core.cpp ${SOFTWARE_SHA_SOURCES})
target_compile_features(f02_postage_core_software PRIVATE cxx_std_17)
target_compile_definitions(f02_postage_core_software PRIVATE F02_SOFTWARE_SHA=1)
target_include_directories(f02_postage_core_software PRIVATE "${ROOT}/modules/core_chat/include"
    "${ROOT}/platform/linux/common/include" "${SOFTWARE_SHA_DIR}")
target_compile_options(f02_postage_core_software PRIVATE -UNDEBUG -fno-exceptions -fno-rtti
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie -fstack-usage)
target_link_options(f02_postage_core_software PRIVATE -fsanitize=address,undefined -no-pie)
set(SOFTWARE_SHA_INPUTS ${INPUTS} ${SOFTWARE_SHA_SOURCES} ${SOFTWARE_SHA_HEADERS}
    "${ROOT}/modules/core_chat/include/chat/infra/lxmf/lxmf_propagation_postage.h"
    "${ROOT}/modules/core_chat/include/chat/infra/lxmf/lxmf_postage_sha256.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SOFTWARE_SHA_INPUTS})
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/manifest.py"
    "${CMAKE_CURRENT_BINARY_DIR}/core_software_manifest.json" "${ROOT}" ${SOFTWARE_SHA_INPUTS}
    COMMAND_ERROR_IS_FATAL ANY)
set(JOB_INPUTS ${INPUTS} ${METADATA_HEADERS} "${CMAKE_CURRENT_LIST_DIR}/probe_job.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/reference_job.py"
    "${ROOT}/platform/linux/common/include/chat/linux_delivery_postage.h"
    "${ROOT}/platform/linux/common/include/chat/linux_reticulum_links.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${JOB_INPUTS})
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/manifest.py"
    "${CMAKE_CURRENT_BINARY_DIR}/job_manifest.json" "${ROOT}" ${JOB_INPUTS}
    COMMAND_ERROR_IS_FATAL ANY)

# Full runtime is opt-in and requires the coordinated common-source freeze.
# The isolated targets above never build or link it.
option(F02_BUILD_SENDER "Build the coordinated actual Linux worker acceptance target" OFF)
if(F02_BUILD_SENDER)
    if(NOT TARGET linux_ratchet_runtime)
        message(FATAL_ERROR "F02 sender requires the coordinated existing linux_ratchet_runtime target")
    endif()
    get_target_property(F02_RUNTIME_INCLUDES linux_ratchet_runtime INCLUDE_DIRECTORIES)
    if(NOT F02_RUNTIME_INCLUDES)
        message(FATAL_ERROR "Shared Linux runtime include closure is unavailable")
    endif()
    set(SYMBOL_INCLUDES)
    foreach(path IN LISTS F02_RUNTIME_INCLUDES)
        list(APPEND SYMBOL_INCLUDES "-I${path}")
    endforeach()
    execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -std=c++20 ${SYMBOL_INCLUDES}
        -c "${CMAKE_CURRENT_LIST_DIR}/prepared_symbol.cpp" -o "${CMAKE_CURRENT_BINARY_DIR}/prepared_symbol.o"
        COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND "${CMAKE_NM}" --undefined-only "${CMAKE_CURRENT_BINARY_DIR}/prepared_symbol.o"
        OUTPUT_VARIABLE PREPARED_SYMBOLS COMMAND_ERROR_IS_FATAL ANY)
    string(REGEX MATCH "[^ \r\n]+encodePropagatedEnvelope[^ \r\n]+" PREPARED_SYMBOL "${PREPARED_SYMBOLS}")
    if(NOT PREPARED_SYMBOL)
        message(FATAL_ERROR "Production prepared encoder ABI symbol not found")
    endif()
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/prepared_symbol.h" "#define PREPARED_SYMBOL \"${PREPARED_SYMBOL}\"\n")
    add_executable(f02_postage_sender probe_sender.cpp prepared_capture.cpp)
    target_include_directories(f02_postage_sender PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_options(f02_postage_sender PRIVATE -UNDEBUG -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie)
    target_link_options(f02_postage_sender PRIVATE -fsanitize=address,undefined -no-pie "-Wl,--wrap=${PREPARED_SYMBOL}"
        "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/f02_postage_sender.map")
    target_link_libraries(f02_postage_sender PRIVATE linux_ratchet_runtime)
endif()
