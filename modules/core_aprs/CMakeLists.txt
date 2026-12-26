if(ESP_PLATFORM OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "core_aprs production integration is Linux-only")
endif()
get_filename_component(aprs_protocol_root "${CMAKE_CURRENT_LIST_DIR}/../../third_party/aprs_weave" ABSOLUTE)
add_library(trailmate_aprs_protocol STATIC
    "${aprs_protocol_root}/src/protocol/protocol.cpp"
    "${aprs_protocol_root}/src/protocol/rf_frame.cpp"
    "${aprs_protocol_root}/src/protocol/rf_encode.cpp"
    "${aprs_protocol_root}/src/protocol/position.cpp"
    "${aprs_protocol_root}/src/protocol/mice.cpp"
    "${aprs_protocol_root}/src/protocol/weather.cpp"
    "${aprs_protocol_root}/src/protocol/report.cpp"
    "${aprs_protocol_root}/src/protocol/symbols.cpp"
    "${aprs_protocol_root}/src/protocol/beacon.cpp"
    "${aprs_protocol_root}/src/protocol/symbol_art.cpp")
target_sources(trailmate_aprs_protocol PRIVATE "${aprs_protocol_root}/src/services/beacon_schedule.cpp")
target_include_directories(trailmate_aprs_protocol PUBLIC "${aprs_protocol_root}/include")
target_compile_features(trailmate_aprs_protocol PUBLIC cxx_std_20)
add_library(trailmate_aprs_service STATIC src/service.cpp)
target_include_directories(trailmate_aprs_service PUBLIC include)
target_link_libraries(trailmate_aprs_service PUBLIC trailmate_radio_aprs_contracts PRIVATE trailmate_aprs_protocol)
target_compile_features(trailmate_aprs_service PUBLIC cxx_std_20)
add_library(trailmate_aprs_settings_editor STATIC EXCLUDE_FROM_ALL src/settings_editor.cpp)
target_include_directories(trailmate_aprs_settings_editor PUBLIC include)
target_link_libraries(trailmate_aprs_settings_editor PUBLIC trailmate_aprs_service PRIVATE trailmate_aprs_protocol)
target_compile_features(trailmate_aprs_settings_editor PUBLIC cxx_std_20)
