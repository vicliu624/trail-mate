cmake_minimum_required(VERSION 3.20)
project(pn_canonical LANGUAGES CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_package(OpenSSL REQUIRED)
add_executable(pn_canonical probe.cpp)
target_compile_features(pn_canonical PRIVATE cxx_std_17)
target_compile_definitions(pn_canonical PRIVATE TRAIL_MATE_HAS_OPENSSL=1)
target_include_directories(pn_canonical PRIVATE "${ROOT}/modules/core_chat/include" "${ROOT}/platform/linux/common/include")
target_link_libraries(pn_canonical PRIVATE OpenSSL::Crypto)
target_compile_options(pn_canonical PRIVATE -UNDEBUG -Wall -Wextra -Werror -Wno-deprecated-declarations
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie -fstack-usage)
target_link_options(pn_canonical PRIVATE -fsanitize=address,undefined -no-pie "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/pn_canonical.map")
enable_testing()
add_test(NAME pn_canonical_lifecycle COMMAND pn_canonical --component)
set_tests_properties(pn_canonical_lifecycle PROPERTIES ENVIRONMENT
    "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")

add_executable(pn_canonical_software probe.cpp "${ROOT}/third_party/rweather_crypto/SHA256.cpp"
    "${ROOT}/third_party/rweather_crypto/Hash.cpp" "${ROOT}/third_party/rweather_crypto/Crypto.cpp")
target_compile_features(pn_canonical_software PRIVATE cxx_std_17)
target_compile_definitions(pn_canonical_software PRIVATE TRAIL_MATE_HAS_OPENSSL=1 PN_SOFTWARE_BACKEND=1)
target_include_directories(pn_canonical_software PRIVATE "${ROOT}/modules/core_chat/include"
    "${ROOT}/platform/linux/common/include" "${ROOT}/third_party/rweather_crypto")
target_link_libraries(pn_canonical_software PRIVATE OpenSSL::Crypto)
target_compile_options(pn_canonical_software PRIVATE -UNDEBUG -Wall -Wextra -Werror -Wno-deprecated-declarations
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie -fstack-usage)
target_link_options(pn_canonical_software PRIVATE -fsanitize=address,undefined -no-pie
    "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/pn_canonical_software.map")
add_test(NAME pn_canonical_software_lifecycle COMMAND pn_canonical_software --component)
set_tests_properties(pn_canonical_software_lifecycle PROPERTIES ENVIRONMENT
    "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1;UBSAN_OPTIONS=halt_on_error=1")
