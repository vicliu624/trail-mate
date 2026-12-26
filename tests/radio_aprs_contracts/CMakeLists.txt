cmake_minimum_required(VERSION 3.20)
project(radio_aprs_contract_review LANGUAGES CXX)
enable_testing()

get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(CONTRACT_INCLUDE "${REPO}/modules/radio_aprs_contracts/include")

# Host validation compiles declarations directly. It does not enable a production
# backend or bypass the Linux-only module target in an application build.
add_executable(radio_aprs_contract_review test_contracts.cpp)
target_include_directories(radio_aprs_contract_review PRIVATE "${CONTRACT_INCLUDE}")
set_target_properties(radio_aprs_contract_review PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

foreach(header IN ITEMS communication_types radio_packet_port radio_adapter aprs_settings aprs_service)
    set(source "${CMAKE_CURRENT_BINARY_DIR}/${header}_standalone.cpp")
    file(WRITE "${source}" "#include \"radio_aprs/${header}.h\"\n")
    target_sources(radio_aprs_contract_review PRIVATE "${source}")
endforeach()

add_test(NAME radio_aprs_contract_review COMMAND radio_aprs_contract_review)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME radio_aprs_linux_boundary
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/test_platform_gate.py"
    --cmake "${CMAKE_COMMAND}" --generator "${CMAKE_GENERATOR}" --work "${CMAKE_CURRENT_BINARY_DIR}/platform-gates")
