include_guard(GLOBAL)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
set(_tm_theme_root "${CMAKE_CURRENT_LIST_DIR}/..")
add_library(trailmate_linux_themes STATIC
    "${_tm_theme_root}/platform/linux/common/src/linux_themes/library.cpp")
target_compile_features(trailmate_linux_themes PUBLIC cxx_std_17)
target_include_directories(trailmate_linux_themes PUBLIC
    "${_tm_theme_root}/platform/linux/common/include"
    "${_tm_theme_root}/modules/ui_shared/include")
target_compile_definitions(trailmate_linux_themes PRIVATE TRAIL_MATE_THEME_RUNTIME=1)
target_link_libraries(trailmate_linux_themes PUBLIC OpenSSL::Crypto)

add_executable(trailmate-theme "${_tm_theme_root}/platform/linux/common/tools/theme_cli.cpp")
target_link_libraries(trailmate-theme PRIVATE trailmate_linux_themes)
install(TARGETS trailmate-theme RUNTIME DESTINATION bin COMPONENT Runtime)
unset(_tm_theme_root)
