cmake_minimum_required(VERSION 3.20)
project(group_import_guard LANGUAGES C CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(SQLite3 REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)
add_executable(group_import_guard main.cpp
    "${REPO}/platform/linux/common/src/app/linux_tms_store.cpp"
    "${REPO}/platform/linux/common/src/app/linux_tms_document.cpp"
    "${REPO}/platform/linux/common/src/chat/linux_reticulum_network_store.cpp"
    "${REPO}/platform/linux/common/src/platform/ui/settings_store.cpp"
    "${REPO}/platform/linux/common/src/platform/linux/runtime_paths.cpp"
    "${REPO}/platform/linux/common/src/platform/linux/geocaching_crypto.cpp"
    "${REPO}/modules/core_sys/src/app/tms_config_codec.cpp"
    "${REPO}/modules/core_chat/src/infra/mesh_protocol_utils.cpp"
    "${REPO}/modules/core_chat/third_party/nanopb/pb_common.c"
    "${REPO}/modules/core_chat/third_party/nanopb/pb_encode.c"
    "${REPO}/modules/core_chat/third_party/nanopb/pb_decode.c"
    "${REPO}/modules/core_chat/generated/meshtastic/localonly.pb.cpp"
    "${REPO}/modules/core_chat/generated/meshtastic/module_config.pb.cpp"
    "${REPO}/modules/core_chat/generated/meshtastic/config.pb.cpp"
    "${REPO}/modules/core_chat/generated/meshtastic/device_ui.pb.cpp")
target_compile_features(group_import_guard PRIVATE cxx_std_20)
target_compile_definitions(group_import_guard PRIVATE TRAIL_MATE_LORA_TX_POWER_MAX_DBM=22 TRAIL_MATE_HAS_OPENSSL=1)
foreach(module IN ITEMS core_sys core_chat core_phone core_gps core_geocaching core_track_sharing)
    target_include_directories(group_import_guard PRIVATE "${REPO}/modules/${module}/include")
endforeach()
target_include_directories(group_import_guard PRIVATE "${REPO}/platform/linux/common/include"
    "${REPO}/modules/core_chat/generated" "${REPO}/modules/core_chat/third_party/nanopb")
target_compile_options(group_import_guard PRIVATE -UNDEBUG -g -fsanitize=address,undefined
    -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie -ffunction-sections -fdata-sections)
target_link_options(group_import_guard PRIVATE -fsanitize=address,undefined -no-pie -Wl,--gc-sections
    "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/group_import_guard.map")
target_link_libraries(group_import_guard PRIVATE SQLite::SQLite3 OpenSSL::Crypto Threads::Threads)
