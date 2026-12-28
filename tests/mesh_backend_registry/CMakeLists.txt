cmake_minimum_required(VERSION 3.20)
project(mesh_backend_registry LANGUAGES CXX)
enable_testing()
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(CHAT "${ROOT}/modules/core_chat")
set(GENERATED "${CMAKE_CURRENT_BINARY_DIR}/stubs")
# Stub only hardware. Compile both real factory files and the real router.
foreach(header IN ITEMS board/LoraBoard.h
        platform/esp/arduino_common/chat/infra/meshcore/meshcore_adapter.h
        platform/esp/arduino_common/chat/infra/meshtastic/mt_adapter.h
        platform/esp/arduino_common/chat/infra/reticulum/reticulum_adapter.h
        platform/nrf52/arduino_common/chat/infra/meshcore/meshcore_radio_adapter.h
        platform/nrf52/arduino_common/chat/infra/meshtastic/meshtastic_radio_adapter.h)
    file(WRITE "${GENERATED}/${header}" "#include \"radio_fixture.h\"\n")
endforeach()

# Use the production cache and write gates without mounting an Arduino FS.
function(extract_functions source output)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" text)
    file(WRITE "${output}" "")
    foreach(signature IN LISTS ARGN)
        string(FIND "${text}" "${signature}(" start)
        if(start LESS 0)
            message(FATAL_ERROR "Missing ${signature} in ${source}")
        endif()
        string(SUBSTRING "${text}" ${start} -1 tail)
        string(FIND "${tail}" "\n}" end)
        if(end LESS 0)
            message(FATAL_ERROR "Missing body for ${signature}")
        endif()
        math(EXPR length "${end} + 2")
        string(SUBSTRING "${tail}" 0 ${length} body)
        file(APPEND "${output}" "${body}\n")
    endforeach()
endfunction()

extract_functions("${ROOT}/platform/linux/common/src/app/linux_app_services.cpp"
    "${GENERATED}/linux_backend.inc" "bool is_supported_protocol")
extract_functions("${ROOT}/apps/nrf52_node/src/nrf52_node_app_facade_runtime.cpp"
    "${GENERATED}/switch_backend.inc" "bool AppFacadeRuntime::switchMeshProtocol")

add_library(backends STATIC
    "${ROOT}/platform/esp/arduino_common/src/chat/infra/protocol_factory.cpp"
    "${ROOT}/platform/nrf52/protocol/nrf52_protocol_factory.cpp"
    "${CHAT}/src/infra/mesh_adapter_router_core.cpp"
    "${CHAT}/src/infra/mesh_protocol_utils.cpp"
    "${CHAT}/src/infra/meshtastic/mt_region.cpp"
    "${CHAT}/src/infra/meshcore/mc_region_presets.cpp")
target_compile_features(backends PUBLIC cxx_std_17)
target_compile_definitions(backends PUBLIC TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22)
target_include_directories(backends PUBLIC "${GENERATED}" "${CMAKE_CURRENT_LIST_DIR}" "${ROOT}"
    "${ROOT}/platform/esp/arduino_common/include" "${ROOT}/platform/nrf52/arduino_common/include"
    "${CHAT}/include" "${CHAT}/generated" "${CHAT}/third_party/nanopb"
    "${ROOT}/modules/core_sys/include" "${ROOT}/modules/core_gps/include")

foreach(board IN ITEMS gat562_mesh_evb_pro t_echo_lite)
    extract_functions("${ROOT}/boards/${board}/src/settings_store.cpp" "${GENERATED}/${board}/store.inc"
        "bool saveToFs" "void markDeferredSaveDirty" "void ensureCacheLoaded" "void normalizeConfig"
        "bool loadAppConfig" "void cacheAppConfig" "bool saveAppConfig" "void queueSaveAppConfig"
        "void queueSaveMessageToneVolume" "bool tickDeferredSave" "bool hasDeferredSavePending")
    add_executable(registry_${board} test_factory.cpp)
    target_link_libraries(registry_${board} PRIVATE backends)
    target_include_directories(registry_${board} PRIVATE "${GENERATED}/${board}")
    target_compile_options(registry_${board} PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/UNDEBUG,-UNDEBUG>)
    add_test(NAME registry_${board} COMMAND registry_${board})
endforeach()
