# Linux composition consumes this reviewed contract. Host declaration tests
# include headers directly without enabling a non-Linux production backend.
if(ESP_PLATFORM OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "radio_aprs_contracts production integration is Linux-only")
endif()

add_library(trailmate_radio_aprs_contracts INTERFACE)
target_include_directories(trailmate_radio_aprs_contracts INTERFACE "${CMAKE_CURRENT_LIST_DIR}/include")
target_compile_features(trailmate_radio_aprs_contracts INTERFACE cxx_std_17)
