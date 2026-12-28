cmake_minimum_required(VERSION 3.20)
project(TrailMateLinuxCardputerZero LANGUAGES C CXX)
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/TrailMateTmapProducer.cmake")
trailmate_install_tmap_producer(trailmate-cardputer-zero)

include(CTest)

set(TRAIL_MATE_REPO_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../.."
    CACHE PATH "Trail Mate repository root")

include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateLicenseNotices.cmake")
include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateUxPacks.cmake")
trailmate_add_ui_lvgl_ux_packs(trailmate_ui_lvgl_ux_packs)

include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateProjectVersion.cmake")
set(TRAIL_MATE_CARDPUTER_ZERO_PACKAGE_VERSION "${TRAIL_MATE_DEBIAN_PROJECT_VERSION}"
    CACHE STRING "Debian package version for trailmate-cardputer-zero")
option(TRAIL_MATE_CARDPUTER_ZERO_BUILD_SCREENSHOT_CAPTURE
       "Build the Cardputer Zero shared-LVGL screenshot capture tool."
       ON)
option(TRAIL_MATE_CARDPUTER_ZERO_BUILD_DEVICE
       "Build the Cardputer Zero Wayland device executable and fbdev fallback."
       ON)
option(TRAIL_MATE_CARDPUTER_ZERO_ENABLE_DEB_PACKAGE
       "Enable the Cardputer Zero CPack Debian package target."
       OFF)

add_library(trailmate_linux_cardputer_zero_shell
    src/cardputer_zero_input_method_port.cpp
    src/cardputer_zero_notification_port.cpp
    src/linux_cardputer_zero_app_shell.cpp
    "${TRAIL_MATE_REPO_ROOT}/modules/product_composition/src/target_profile.cpp"
    "${TRAIL_MATE_REPO_ROOT}/modules/product_composition/src/target_ux_binding.cpp")

target_include_directories(trailmate_linux_cardputer_zero_shell
    PUBLIC
        "${CMAKE_CURRENT_LIST_DIR}/src"
        "${TRAIL_MATE_REPO_ROOT}"
        "${TRAIL_MATE_REPO_ROOT}/modules/product_composition/include"
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_lvgl_ux_packs/include")

target_link_libraries(trailmate_linux_cardputer_zero_shell
    PUBLIC
        trailmate_ui_lvgl_ux_packs)

target_compile_features(trailmate_linux_cardputer_zero_shell PUBLIC cxx_std_17)

if(TRAIL_MATE_CARDPUTER_ZERO_BUILD_SCREENSHOT_CAPTURE OR TRAIL_MATE_CARDPUTER_ZERO_BUILD_DEVICE)
    find_package(Threads REQUIRED)

    if(NOT TARGET lvgl)
        set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
        set(LV_BUILD_CONF_DIR
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include"
            CACHE PATH "LVGL configuration directory for Linux Cardputer Zero"
            FORCE)
        set(TRAIL_MATE_LOCAL_LVGL_DIR
            "${TRAIL_MATE_REPO_ROOT}/managed_components/lvgl__lvgl")
        if(EXISTS "${TRAIL_MATE_LOCAL_LVGL_DIR}/CMakeLists.txt")
            add_subdirectory(
                "${TRAIL_MATE_LOCAL_LVGL_DIR}"
                "${CMAKE_BINARY_DIR}/managed_components/lvgl__lvgl"
                EXCLUDE_FROM_ALL)
        else()
            include(FetchContent)
            FetchContent_Declare(lvgl
                GIT_REPOSITORY https://github.com/lvgl/lvgl.git
                GIT_TAG v9.4.0
                GIT_SHALLOW TRUE)
            FetchContent_GetProperties(lvgl)
            if(NOT lvgl_POPULATED)
                FetchContent_Populate(lvgl)
            endif()
            add_subdirectory(
                "${lvgl_SOURCE_DIR}"
                "${lvgl_BINARY_DIR}"
                EXCLUDE_FROM_ALL)
        endif()
    endif()

    include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateLinuxSources.cmake")
    trailmate_add_linux_common(
        trailmate_cardputer_zero_linux_common ENABLE_MEDIA)
    trailmate_add_linux_ui_shell(
        trailmate_cardputer_zero_ui_shell
        trailmate_cardputer_zero_linux_common)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        include("${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/TrailMateLvglThemes.cmake")
        trailmate_enable_lvgl_themes(trailmate_cardputer_zero_ui_shell)
        target_compile_definitions(trailmate_cardputer_zero_ui_shell PRIVATE TRAIL_MATE_LINUX_THEME_ZERO=1)
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux"
       AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
        set(cardputer_zero_arm64_asset_sources "")
        foreach(source_path IN LISTS TRAIL_MATE_LINUX_UI_SHELL_SOURCES)
            if(source_path MATCHES "/modules/ui_shared/src/ui/assets/.*\\.c$")
                list(APPEND cardputer_zero_arm64_asset_sources "${source_path}")
            endif()
        endforeach()
        if(cardputer_zero_arm64_asset_sources)
            set_source_files_properties(
                ${cardputer_zero_arm64_asset_sources}
                PROPERTIES COMPILE_OPTIONS "-O0")
        endif()
    endif()
endif()

if(TRAIL_MATE_CARDPUTER_ZERO_BUILD_DEVICE AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include(GNUInstallDirs)
    configure_file(packaging/70-trailmate-cardputer-zero.rules
        "${CMAKE_CURRENT_BINARY_DIR}/70-trailmate-cardputer-zero.rules" @ONLY NEWLINE_STYLE UNIX)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/70-trailmate-cardputer-zero.rules"
        DESTINATION "lib/udev/rules.d"
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    set(TRAIL_MATE_CARDPUTER_ZERO_PRIVATE_LIBDIR
        "lib/trailmate-cardputer-zero")
    set(CMAKE_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS
        OWNER_READ OWNER_WRITE OWNER_EXECUTE
        GROUP_READ GROUP_EXECUTE
        WORLD_READ WORLD_EXECUTE)

    find_package(PkgConfig REQUIRED)
    pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
    pkg_check_modules(WAYLAND_PROTOCOLS REQUIRED wayland-protocols)
    pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon)
    find_program(WAYLAND_SCANNER_EXECUTABLE wayland-scanner REQUIRED)

    pkg_get_variable(TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_PROTOCOLS_DIR
        wayland-protocols pkgdatadir)
    set(TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_GENERATED_DIR
        "${CMAKE_BINARY_DIR}/generated/cardputer_zero_wayland")
    set(TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_XML
        "${TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml")
    set(TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_XML
        "${TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_PROTOCOLS_DIR}/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml")
    set(TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_HEADER
        "${TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_GENERATED_DIR}/xdg-shell-client-protocol.h")
    set(TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_SOURCE
        "${TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_GENERATED_DIR}/xdg-shell-protocol.c")
    set(TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_HEADER
        "${TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_GENERATED_DIR}/xdg-decoration-unstable-v1-client-protocol.h")
    set(TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_SOURCE
        "${TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_GENERATED_DIR}/xdg-decoration-unstable-v1-protocol.c")

    if(NOT EXISTS "${TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_XML}")
        message(FATAL_ERROR
            "xdg-shell.xml not found at ${TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_XML}")
    endif()
    if(NOT EXISTS "${TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_XML}")
        message(FATAL_ERROR
            "xdg-decoration-unstable-v1.xml not found at ${TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_XML}")
    endif()

    file(MAKE_DIRECTORY "${TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_GENERATED_DIR}")
    set(TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_XML
        "${TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_PROTOCOLS_DIR}/unstable/text-input/text-input-unstable-v3.xml")
    set(TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_HEADER
        "${TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_GENERATED_DIR}/text-input-unstable-v3-client-protocol.h")
    set(TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_SOURCE
        "${TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_GENERATED_DIR}/text-input-unstable-v3-protocol.c")
    add_custom_command(OUTPUT "${TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_HEADER}"
        COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" client-header
            "${TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_XML}" "${TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_HEADER}"
        DEPENDS "${TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_XML}" VERBATIM)
    add_custom_command(OUTPUT "${TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_SOURCE}"
        COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" private-code
            "${TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_XML}" "${TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_SOURCE}"
        DEPENDS "${TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_XML}" VERBATIM)
    add_custom_command(
        OUTPUT "${TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_HEADER}"
        COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" client-header
                "${TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_XML}"
                "${TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_HEADER}"
        DEPENDS "${TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_XML}"
        VERBATIM)
    add_custom_command(
        OUTPUT "${TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_SOURCE}"
        COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" private-code
                "${TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_XML}"
                "${TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_SOURCE}"
        DEPENDS "${TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_XML}"
        VERBATIM)
    add_custom_command(
        OUTPUT "${TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_HEADER}"
        COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" client-header
                "${TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_XML}"
                "${TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_HEADER}"
        DEPENDS "${TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_XML}"
        VERBATIM)
    add_custom_command(
        OUTPUT "${TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_SOURCE}"
        COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" private-code
                "${TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_XML}"
                "${TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_SOURCE}"
        DEPENDS "${TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_XML}"
        VERBATIM)

    add_library(trailmate_cardputer_zero_wayland_protocol STATIC
        "${TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_SOURCE}"
        "${TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_HEADER}"
        "${TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_SOURCE}"
        "${TRAIL_MATE_CARDPUTER_ZERO_XDG_SHELL_HEADER}"
        "${TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_SOURCE}"
        "${TRAIL_MATE_CARDPUTER_ZERO_XDG_DECORATION_HEADER}")
    target_include_directories(trailmate_cardputer_zero_wayland_protocol
        PUBLIC "${TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_GENERATED_DIR}")
    target_link_libraries(trailmate_cardputer_zero_wayland_protocol
        PUBLIC PkgConfig::WAYLAND_CLIENT)
    if(BUILD_TESTING)
        pkg_check_modules(WAYLAND_SERVER REQUIRED IMPORTED_TARGET wayland-server)
        set(TRAIL_MATE_TEXT_INPUT_SERVER_HEADER "${TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_GENERATED_DIR}/text-input-unstable-v3-server-protocol.h")
        add_custom_command(OUTPUT "${TRAIL_MATE_TEXT_INPUT_SERVER_HEADER}"
            COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" server-header
                "${TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_XML}" "${TRAIL_MATE_TEXT_INPUT_SERVER_HEADER}"
            DEPENDS "${TRAIL_MATE_CARDPUTER_ZERO_TEXT_INPUT_XML}" VERBATIM)
        add_executable(trailmate_linux_wayland_text_input_test tests/linux_wayland_text_input_test.cpp
            "${TRAIL_MATE_TEXT_INPUT_SERVER_HEADER}")
        target_include_directories(trailmate_linux_wayland_text_input_test PRIVATE "${CMAKE_CURRENT_LIST_DIR}/src"
            "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}")
        target_link_libraries(trailmate_linux_wayland_text_input_test PRIVATE
            trailmate_cardputer_zero_wayland_protocol PkgConfig::WAYLAND_SERVER)
        target_compile_options(trailmate_linux_wayland_text_input_test PRIVATE -UNDEBUG)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
            target_compile_options(trailmate_linux_wayland_text_input_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(trailmate_linux_wayland_text_input_test PRIVATE -fsanitize=address,undefined)
        endif()
        add_test(NAME trailmate_linux_wayland_text_input COMMAND trailmate_linux_wayland_text_input_test)
        add_executable(trailmate_linux_wayland_resource_test
            tests/linux_wayland_resource_test.cpp
            src/platform/wayland/wayland_presenter.cpp
            "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}/core/canvas.cpp")
        target_include_directories(trailmate_linux_wayland_resource_test PRIVATE
            "${CMAKE_CURRENT_LIST_DIR}/src" "${TRAIL_MATE_LINUX_COMMON_SRC_ROOT}")
        target_link_libraries(trailmate_linux_wayland_resource_test PRIVATE
            trailmate_cardputer_zero_wayland_protocol PkgConfig::WAYLAND_SERVER
            PkgConfig::XKBCOMMON Threads::Threads)
        target_compile_features(trailmate_linux_wayland_resource_test PRIVATE cxx_std_20)
        target_compile_options(trailmate_linux_wayland_resource_test PRIVATE -UNDEBUG)
        add_test(NAME trailmate_linux_wayland_resources COMMAND trailmate_linux_wayland_resource_test)
    endif()

    add_executable(trailmate_cardputer_zero_wayland
        src/cardputer_zero_wayland_main.cpp
        src/platform/wayland/wayland_presenter.cpp)
    target_include_directories(trailmate_cardputer_zero_wayland
        PRIVATE
            "${CMAKE_CURRENT_LIST_DIR}/src"
            "${TRAIL_MATE_CARDPUTER_ZERO_WAYLAND_GENERATED_DIR}")
    target_link_libraries(trailmate_cardputer_zero_wayland
        PRIVATE
            trailmate_cardputer_zero_ui_shell
            trailmate_cardputer_zero_wayland_protocol
            PkgConfig::WAYLAND_CLIENT
            PkgConfig::XKBCOMMON
            rt)
    target_compile_features(trailmate_cardputer_zero_wayland PRIVATE cxx_std_20)
    set_target_properties(trailmate_cardputer_zero_wayland
        PROPERTIES OUTPUT_NAME "trailmate-cardputer-zero")

    add_executable(trailmate_cardputer_zero_fbdev
        src/cardputer_zero_main.cpp
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/rpi/src/platform/device/evdev_input.cpp"
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/rpi/src/platform/device/linux_framebuffer_platform.cpp")
    target_include_directories(trailmate_cardputer_zero_fbdev
        PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/rpi/src")
    target_link_libraries(trailmate_cardputer_zero_fbdev
        PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_features(trailmate_cardputer_zero_fbdev PRIVATE cxx_std_20)
    set_target_properties(trailmate_cardputer_zero_fbdev
        PROPERTIES OUTPUT_NAME "trailmate-cardputer-zero-fbdev")

    install(TARGETS trailmate_cardputer_zero_wayland trailmate_cardputer_zero_fbdev
        RUNTIME DESTINATION "${TRAIL_MATE_CARDPUTER_ZERO_PRIVATE_LIBDIR}"
        PERMISSIONS
            OWNER_READ OWNER_WRITE OWNER_EXECUTE
            GROUP_READ GROUP_EXECUTE
            WORLD_READ WORLD_EXECUTE)
    configure_file(packaging/trailmate-cardputer-zero-applaunch
        "${CMAKE_CURRENT_BINARY_DIR}/trailmate-cardputer-zero-applaunch"
        @ONLY NEWLINE_STYLE UNIX)
    install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/trailmate-cardputer-zero-applaunch"
        DESTINATION "${TRAIL_MATE_CARDPUTER_ZERO_PRIVATE_LIBDIR}"
        PERMISSIONS
            OWNER_READ OWNER_WRITE OWNER_EXECUTE
            GROUP_READ GROUP_EXECUTE
            WORLD_READ WORLD_EXECUTE)
    install(FILES README.md
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/trailmate-cardputer-zero"
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    install(FILES "${TRAIL_MATE_REPO_ROOT}/third_party/bzip2/LICENSE"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/trailmate-cardputer-zero"
        RENAME copyright-bzip2
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    install(FILES "${TRAIL_MATE_REPO_ROOT}/third_party/rweather_crypto/LICENSE"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/trailmate-cardputer-zero"
        RENAME copyright-rweather-Crypto
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    install(FILES packaging/trailmate-cardputer-zero.desktop
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/APPLaunch/applications"
        RENAME trailmate.desktop
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    install(FILES packaging/trailmate-cardputer-zero.png
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/APPLaunch/share/images"
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)

    if(TRAIL_MATE_CARDPUTER_ZERO_ENABLE_DEB_PACKAGE)
        set(CPACK_GENERATOR "DEB")
        configure_file(packaging/postinst "${CMAKE_CURRENT_BINARY_DIR}/postinst" @ONLY NEWLINE_STYLE UNIX)
        set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA "${CMAKE_CURRENT_BINARY_DIR}/postinst")
        set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION TRUE)
        set(CPACK_PACKAGE_NAME "trailmate-cardputer-zero")
        set(CPACK_PACKAGE_VENDOR "Trail Mate")
        set(CPACK_PACKAGE_CONTACT "Trail Mate Maintainers")
        set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
            "Trail Mate Cardputer Zero Linux shell")
        set(CPACK_PACKAGE_VERSION "${TRAIL_MATE_CARDPUTER_ZERO_PACKAGE_VERSION}")
        set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
        set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
        set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "arm64")
        set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Trail Mate Maintainers")
        set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
        set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
        set(CPACK_DEBIAN_PACKAGE_DEPENDS
            "libc6, libstdc++6, libgcc-s1, libsqlite3-0, libcurl4, libssl3, libarchive13, libfreetype6, libjpeg62-turbo, libpng16-16, libsdl2-2.0-0, libwayland-client0, libxkbcommon0, libnotify-bin, gdal-bin, unzip, ca-certificates, network-manager, osmium-tool")
        set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS OFF)
        if(TRAIL_MATE_TMAP_PRODUCER_DIR)
            string(APPEND CPACK_DEBIAN_PACKAGE_DEPENDS ", libicu72 | libicu74 | libicu76")
        endif()
        set(CPACK_DEBIAN_PACKAGE_DESCRIPTION
            "Trail Mate Cardputer Zero Wayland shell for the portable Linux device.")
        include(CPack)
    endif()
elseif(TRAIL_MATE_CARDPUTER_ZERO_BUILD_DEVICE)
    message(STATUS "Cardputer Zero device executables are enabled only on Linux hosts.")
endif()

if(TRAIL_MATE_CARDPUTER_ZERO_BUILD_SCREENSHOT_CAPTURE)
    add_executable(trailmate_linux_cardputer_zero_screenshot_capture
        tools/cardputer_zero_screenshot_capture.cpp)
    target_link_libraries(trailmate_linux_cardputer_zero_screenshot_capture
        PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_features(trailmate_linux_cardputer_zero_screenshot_capture
        PRIVATE cxx_std_20)
endif()

if(BUILD_TESTING)
    add_executable(trailmate_linux_appdata_channel_access_test tests/linux_appdata_channel_access_test.cpp)
    target_include_directories(trailmate_linux_appdata_channel_access_test PRIVATE "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include")
    target_compile_features(trailmate_linux_appdata_channel_access_test PRIVATE cxx_std_20)
    target_compile_options(trailmate_linux_appdata_channel_access_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_appdata_channel_access COMMAND trailmate_linux_appdata_channel_access_test)
    add_executable(trailmate_linux_appdata_worker_access_test tests/linux_appdata_worker_access_test.cpp)
    target_link_libraries(trailmate_linux_appdata_worker_access_test PRIVATE trailmate_cardputer_zero_linux_common)
    target_compile_options(trailmate_linux_appdata_worker_access_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_appdata_worker_access COMMAND trailmate_linux_appdata_worker_access_test)
    set_tests_properties(trailmate_linux_appdata_worker_access PROPERTIES TIMEOUT 20 ENVIRONMENT "TRAIL_MATE_RUNTIME_MODE=local")
    add_executable(trailmate_cardputer_identity_storage_stress_test "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_identity_storage_stress_test.cpp")
    target_link_libraries(trailmate_cardputer_identity_storage_stress_test PRIVATE trailmate_cardputer_zero_linux_common)
    target_compile_options(trailmate_cardputer_identity_storage_stress_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_cardputer_identity_storage_stress COMMAND trailmate_cardputer_identity_storage_stress_test)
    foreach(identity_case IN ITEMS reticulum_identity identity_replacement)
        add_executable(trailmate_cardputer_${identity_case}_test "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_${identity_case}_test.cpp")
        target_link_libraries(trailmate_cardputer_${identity_case}_test PRIVATE trailmate_cardputer_zero_linux_common)
        target_compile_options(trailmate_cardputer_${identity_case}_test PRIVATE -UNDEBUG)
        add_test(NAME trailmate_cardputer_${identity_case} COMMAND trailmate_cardputer_${identity_case}_test)
    endforeach()
    add_executable(trailmate_linux_identity_database_lock_test "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_identity_database_lock_test.cpp")
    target_link_libraries(trailmate_linux_identity_database_lock_test PRIVATE trailmate_cardputer_zero_linux_common)
    target_compile_options(trailmate_linux_identity_database_lock_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_identity_database_lock COMMAND trailmate_linux_identity_database_lock_test)
    add_executable(trailmate_linux_config_chat_roundtrip_test tests/linux_config_chat_roundtrip_test.cpp)
    target_link_libraries(trailmate_linux_config_chat_roundtrip_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_options(trailmate_linux_config_chat_roundtrip_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_config_chat_roundtrip COMMAND trailmate_linux_config_chat_roundtrip_test)
    foreach(walkie_case IN ITEMS service session)
        set(walkie_target "trailmate_cardputer_zero_walkie_${walkie_case}")
        add_executable(${walkie_target} "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_walkie_${walkie_case}_test.cpp")
        target_link_libraries(${walkie_target} PRIVATE trailmate_cardputer_zero_linux_common)
        target_include_directories(${walkie_target} PRIVATE "${TRAIL_MATE_REPO_ROOT}/modules/core_walkie/include")
        target_compile_options(${walkie_target} PRIVATE -UNDEBUG)
        add_test(NAME ${walkie_target} COMMAND ${walkie_target})
        set_tests_properties(${walkie_target} PROPERTIES TIMEOUT 30 ENVIRONMENT "SDL_AUDIODRIVER=dummy")
    endforeach()
    add_executable(trailmate_linux_backlight_screen_test tests/linux_backlight_screen_test.cpp)
    target_link_libraries(trailmate_linux_backlight_screen_test PRIVATE trailmate_cardputer_zero_linux_common)
    target_compile_options(trailmate_linux_backlight_screen_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_backlight_screen COMMAND trailmate_linux_backlight_screen_test)
    add_executable(trailmate_linux_reticulum_radio_announce_test "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_reticulum_radio_announce_test.cpp")
    target_link_libraries(trailmate_linux_reticulum_radio_announce_test PRIVATE trailmate_cardputer_zero_linux_common)
    target_compile_options(trailmate_linux_reticulum_radio_announce_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_reticulum_radio_announce COMMAND trailmate_linux_reticulum_radio_announce_test)
    add_executable(trailmate_cardputer_zero_header_inbox_test tests/linux_cardputer_zero_header_inbox_test.cpp)
    target_link_libraries(trailmate_cardputer_zero_header_inbox_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_options(trailmate_cardputer_zero_header_inbox_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_cardputer_zero_header_inbox COMMAND trailmate_cardputer_zero_header_inbox_test)
    set_tests_properties(trailmate_cardputer_zero_header_inbox PROPERTIES TIMEOUT 30)
    add_executable(trailmate_cardputer_zero_notice_routes_test tests/linux_incoming_notice_routes_test.cpp)
    target_link_libraries(trailmate_cardputer_zero_notice_routes_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_options(trailmate_cardputer_zero_notice_routes_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_cardputer_zero_notice_routes COMMAND trailmate_cardputer_zero_notice_routes_test)
    add_executable(trailmate_cardputer_zero_tmap_keyboard_test tests/linux_tmap_keyboard_test.cpp)
    target_link_libraries(trailmate_cardputer_zero_tmap_keyboard_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_options(trailmate_cardputer_zero_tmap_keyboard_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_cardputer_zero_tmap_keyboard COMMAND trailmate_cardputer_zero_tmap_keyboard_test)
    set_tests_properties(trailmate_cardputer_zero_tmap_keyboard PROPERTIES TIMEOUT 60)
    add_executable(trailmate_cardputer_zero_tmap_creation_test "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_tmap_creation_test.cpp")
    target_link_libraries(trailmate_cardputer_zero_tmap_creation_test PRIVATE trailmate_cardputer_zero_linux_common)
    target_compile_options(trailmate_cardputer_zero_tmap_creation_test PRIVATE -UNDEBUG)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(sx126x_tx_source "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/sx126x_radio.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${sx126x_tx_source}" tests/extract_linux_sx126x_tx.py)
    execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/extract_linux_sx126x_tx.py"
        "${sx126x_tx_source}" "${CMAKE_CURRENT_BINARY_DIR}/linux_sx126x_tx.inc" COMMAND_ERROR_IS_FATAL ANY)
    add_executable(trailmate_linux_sx126x_tx_receive_test tests/linux_sx126x_tx_receive_test.cpp)
    target_include_directories(trailmate_linux_sx126x_tx_receive_test PRIVATE
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include" "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_features(trailmate_linux_sx126x_tx_receive_test PRIVATE cxx_std_20)
    target_compile_options(trailmate_linux_sx126x_tx_receive_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_sx126x_tx_receive COMMAND trailmate_linux_sx126x_tx_receive_test)
    set_tests_properties(trailmate_linux_sx126x_tx_receive PROPERTIES TIMEOUT 20)
    set(tmap_creation_pbf "${CMAKE_CURRENT_BINARY_DIR}/tmap-creation-test.osm.pbf")
    execute_process(COMMAND "${Python3_EXECUTABLE}" "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/make_tmap_creation_pbf.py" "${tmap_creation_pbf}" COMMAND_ERROR_IS_FATAL ANY)
    set(tmap_contract "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/tmap_creation_contract.py")
    file(CHMOD "${tmap_contract}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    foreach(scenario success failure cancel existing)
        add_test(NAME trailmate_cardputer_zero_tmap_creation_${scenario} COMMAND trailmate_cardputer_zero_tmap_creation_test "${tmap_contract}" "${tmap_creation_pbf}" ${scenario})
    endforeach()
    if(TRAIL_MATE_TMAP_TEST_PRODUCER AND NOT CMAKE_CROSSCOMPILING)
        add_executable(trailmate_cardputer_zero_tmap_online_test tests/linux_tmap_online_test.cpp)
        target_link_libraries(trailmate_cardputer_zero_tmap_online_test PRIVATE trailmate_cardputer_zero_linux_common)
        target_compile_options(trailmate_cardputer_zero_tmap_online_test PRIVATE -UNDEBUG)
        add_test(NAME trailmate_cardputer_zero_tmap_online COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/tmap_online_fixture.py" "$<TARGET_FILE:trailmate_cardputer_zero_tmap_online_test>" "${TRAIL_MATE_TMAP_TEST_PRODUCER}")
        set_tests_properties(trailmate_cardputer_zero_tmap_online PROPERTIES TIMEOUT 180)
        add_test(NAME trailmate_cardputer_zero_tmap_creation_real COMMAND trailmate_cardputer_zero_tmap_creation_test "${TRAIL_MATE_TMAP_TEST_PRODUCER}" "${tmap_creation_pbf}" real)
    endif()
    add_executable(trailmate_cardputer_zero_meshtastic_ack_test tests/linux_meshtastic_ack_test.cpp)
    if(TARGET OpenSSL::Crypto)
        add_executable(trailmate_cardputer_zero_node_discovery_test "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_node_discovery_test.cpp")
        target_link_libraries(trailmate_cardputer_zero_node_discovery_test PRIVATE trailmate_cardputer_zero_linux_common)
        target_compile_options(trailmate_cardputer_zero_node_discovery_test PRIVATE -UNDEBUG)
        add_test(NAME trailmate_cardputer_zero_node_discovery COMMAND trailmate_cardputer_zero_node_discovery_test)
    endif()
    target_link_libraries(trailmate_cardputer_zero_meshtastic_ack_test PRIVATE trailmate_cardputer_zero_linux_common)
    target_compile_options(trailmate_cardputer_zero_meshtastic_ack_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_cardputer_zero_meshtastic_ack COMMAND trailmate_cardputer_zero_meshtastic_ack_test)
    set_tests_properties(trailmate_cardputer_zero_meshtastic_ack PROPERTIES TIMEOUT 30)
    foreach(scenario group direct)
        add_executable(trailmate_cardputer_zero_meshcore_${scenario}_test
            "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_meshcore_${scenario}_test.cpp")
        target_link_libraries(trailmate_cardputer_zero_meshcore_${scenario}_test PRIVATE trailmate_cardputer_zero_linux_common)
        target_compile_options(trailmate_cardputer_zero_meshcore_${scenario}_test PRIVATE -UNDEBUG)
        add_test(NAME trailmate_cardputer_zero_meshcore_${scenario} COMMAND trailmate_cardputer_zero_meshcore_${scenario}_test)
    endforeach()
    add_executable(trailmate_cardputer_zero_meshcore_shared_strategy_test
        "${TRAIL_MATE_REPO_ROOT}/modules/core_mesh/tests/test_meshcore_protocol_strategy.cpp")
    target_link_libraries(trailmate_cardputer_zero_meshcore_shared_strategy_test PRIVATE trailmate_cardputer_zero_linux_common)
    target_compile_options(trailmate_cardputer_zero_meshcore_shared_strategy_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_cardputer_zero_meshcore_shared_strategy COMMAND trailmate_cardputer_zero_meshcore_shared_strategy_test)
    add_executable(trailmate_cardputer_zero_wifi_profiles_test
        "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_wifi_profiles_test.cpp")
    target_link_libraries(trailmate_cardputer_zero_wifi_profiles_test PRIVATE trailmate_cardputer_zero_linux_common)
    target_compile_options(trailmate_cardputer_zero_wifi_profiles_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_cardputer_zero_wifi_profiles COMMAND trailmate_cardputer_zero_wifi_profiles_test)
    set_tests_properties(trailmate_cardputer_zero_wifi_profiles PROPERTIES TIMEOUT 60)
    add_executable(trailmate_cardputer_zero_settings_strict_read_test
        "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_settings_strict_read_test.cpp")
    target_link_libraries(trailmate_cardputer_zero_settings_strict_read_test PRIVATE trailmate_cardputer_zero_linux_common)
    target_compile_options(trailmate_cardputer_zero_settings_strict_read_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_cardputer_zero_settings_strict_read COMMAND trailmate_cardputer_zero_settings_strict_read_test)
    add_executable(trailmate_cardputer_zero_settings_reset_test
        "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_settings_reset_test.cpp")
    target_link_libraries(trailmate_cardputer_zero_settings_reset_test PRIVATE trailmate_cardputer_zero_linux_common)
    target_compile_options(trailmate_cardputer_zero_settings_reset_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_cardputer_zero_settings_reset COMMAND trailmate_cardputer_zero_settings_reset_test)
    set_tests_properties(trailmate_cardputer_zero_settings_reset PROPERTIES TIMEOUT 60)
    add_executable(trailmate_cardputer_zero_reticulum_settings_test
        "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_reticulum_network_settings_test.cpp")
    target_link_libraries(trailmate_cardputer_zero_reticulum_settings_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_options(trailmate_cardputer_zero_reticulum_settings_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_cardputer_zero_reticulum_settings COMMAND trailmate_cardputer_zero_reticulum_settings_test)
    if(TARGET trailmate_cardputer_zero_linux_common AND TARGET OpenSSL::Crypto)
        add_executable(trailmate_cardputer_zero_reticulum_network_test
            "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_reticulum_network_routes_test.cpp")
        target_link_libraries(trailmate_cardputer_zero_reticulum_network_test PRIVATE trailmate_cardputer_zero_linux_common)
        target_compile_options(trailmate_cardputer_zero_reticulum_network_test PRIVATE -UNDEBUG)
        add_test(NAME trailmate_cardputer_zero_reticulum_network COMMAND trailmate_cardputer_zero_reticulum_network_test)
        set_tests_properties(trailmate_cardputer_zero_reticulum_network PROPERTIES TIMEOUT 30)

        set(reticulum_ingress_fixture "${TRAIL_MATE_REPO_ROOT}/tests/reticulum_conformance/fixtures/microreticulum_announce_vectors.json")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${reticulum_ingress_fixture}")
        file(READ "${reticulum_ingress_fixture}" reticulum_ingress_fixture_json)
        string(JSON reticulum_ingress_fixture_count LENGTH "${reticulum_ingress_fixture_json}" vectors)
        math(EXPR reticulum_ingress_fixture_last "${reticulum_ingress_fixture_count} - 1")
        set(reticulum_ingress_fixture_dir "${CMAKE_CURRENT_BINARY_DIR}/reticulum_ingress")
        file(MAKE_DIRECTORY "${reticulum_ingress_fixture_dir}")
        file(WRITE "${reticulum_ingress_fixture_dir}/reticulum_announce_vectors.inc" "")
        foreach(index RANGE 0 ${reticulum_ingress_fixture_last})
            string(JSON raw GET "${reticulum_ingress_fixture_json}" vectors ${index} raw_hex)
            file(APPEND "${reticulum_ingress_fixture_dir}/reticulum_announce_vectors.inc" "\"${raw}\",\n")
        endforeach()
        add_executable(trailmate_cardputer_zero_reticulum_ingress_test
            "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_reticulum_ingress_test.cpp")
        target_include_directories(trailmate_cardputer_zero_reticulum_ingress_test PRIVATE "${reticulum_ingress_fixture_dir}")
        target_link_libraries(trailmate_cardputer_zero_reticulum_ingress_test PRIVATE trailmate_cardputer_zero_linux_common)
        target_compile_options(trailmate_cardputer_zero_reticulum_ingress_test PRIVATE -UNDEBUG)
        add_test(NAME trailmate_cardputer_zero_reticulum_ingress COMMAND trailmate_cardputer_zero_reticulum_ingress_test)
        set_tests_properties(trailmate_cardputer_zero_reticulum_ingress PROPERTIES TIMEOUT 30)
        add_executable(trailmate_cardputer_zero_reticulum_fallback_test tests/linux_reticulum_bearer_fallback_test.cpp)
        target_link_libraries(trailmate_cardputer_zero_reticulum_fallback_test PRIVATE trailmate_cardputer_zero_linux_common)
        target_compile_options(trailmate_cardputer_zero_reticulum_fallback_test PRIVATE -UNDEBUG)
        add_test(NAME trailmate_cardputer_zero_reticulum_fallback COMMAND trailmate_cardputer_zero_reticulum_fallback_test)
        set_tests_properties(trailmate_cardputer_zero_reticulum_fallback PROPERTIES TIMEOUT 20)
        add_test(NAME trailmate_cardputer_zero_reticulum_fallback_wifi_only COMMAND trailmate_cardputer_zero_reticulum_fallback_test --wifi-only)
        add_test(NAME trailmate_cardputer_zero_reticulum_fallback_tx_disabled COMMAND trailmate_cardputer_zero_reticulum_fallback_test --mute)
        set_tests_properties(trailmate_cardputer_zero_reticulum_fallback_wifi_only trailmate_cardputer_zero_reticulum_fallback_tx_disabled PROPERTIES TIMEOUT 20)
    endif()
    add_executable(trailmate_linux_lvgl_text_input_test tests/linux_lvgl_text_input_test.cpp)
    target_link_libraries(trailmate_linux_lvgl_text_input_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_options(trailmate_linux_lvgl_text_input_test PRIVATE -UNDEBUG)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_CROSSCOMPILING)
        target_compile_options(trailmate_linux_lvgl_text_input_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(trailmate_linux_lvgl_text_input_test PRIVATE -fsanitize=address,undefined)
    endif()
    add_test(NAME trailmate_linux_lvgl_text_input COMMAND trailmate_linux_lvgl_text_input_test)
    add_executable(trailmate_linux_geocaching_page_test tests/linux_geocaching_page_test.cpp)
    add_executable(trailmate_cardputer_zero_page_help_test tests/linux_cardputer_zero_page_help_test.cpp)
    target_link_libraries(trailmate_cardputer_zero_page_help_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_options(trailmate_cardputer_zero_page_help_test PRIVATE -UNDEBUG)
    foreach(page_index RANGE 0 12)
        add_test(NAME trailmate_cardputer_zero_page_help_${page_index}
                 COMMAND trailmate_cardputer_zero_page_help_test ${page_index})
    endforeach()
    add_executable(trailmate_linux_agenda_page_test tests/linux_agenda_page_test.cpp)
    target_link_libraries(trailmate_linux_agenda_page_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_options(trailmate_linux_agenda_page_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_agenda_page COMMAND trailmate_linux_agenda_page_test "${TRAIL_MATE_REPO_ROOT}/.tmp/agenda-card")
    target_link_libraries(trailmate_linux_geocaching_page_test PRIVATE trailmate_cardputer_zero_ui_shell)
    add_test(NAME trailmate_linux_geocaching_page COMMAND trailmate_linux_geocaching_page_test)
    add_executable(trailmate_linux_cardputer_zero_calculator_test
        tests/linux_cardputer_zero_calculator_test.cpp)
    target_link_libraries(trailmate_linux_cardputer_zero_calculator_test PRIVATE trailmate_cardputer_zero_ui_shell)
    add_test(NAME trailmate_linux_cardputer_zero_calculator COMMAND trailmate_linux_cardputer_zero_calculator_test)
    add_executable(trailmate_linux_cardputer_zero_calculator_engine_test
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/tests/test_calculator_engine.cpp")
    target_link_libraries(trailmate_linux_cardputer_zero_calculator_engine_test PRIVATE trailmate_cardputer_zero_ui_shell)
    add_test(NAME trailmate_linux_cardputer_zero_calculator_engine COMMAND trailmate_linux_cardputer_zero_calculator_engine_test)
    if(TARGET trailmate_cardputer_zero_wayland)
        add_test(NAME trailmate_linux_cardputer_zero_launcher_syntax
                 COMMAND /bin/sh -n "${CMAKE_CURRENT_BINARY_DIR}/trailmate-cardputer-zero-applaunch")
    endif()
    add_executable(trailmate_linux_cardputer_zero_ux_pack_smoke
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_lvgl_ux_packs/tests/test_cardputer_compact_ux_pack.cpp")
    target_link_libraries(trailmate_linux_cardputer_zero_ux_pack_smoke
        PRIVATE trailmate_ui_lvgl_ux_packs)
    add_test(NAME trailmate_linux_cardputer_zero_ux_pack_smoke
             COMMAND trailmate_linux_cardputer_zero_ux_pack_smoke)

    add_executable(trailmate_linux_cardputer_zero_app_shell_smoke
        tests/linux_cardputer_zero_app_shell_smoke.cpp)
    target_link_libraries(trailmate_linux_cardputer_zero_app_shell_smoke
        PRIVATE trailmate_linux_cardputer_zero_shell)
    add_test(NAME trailmate_linux_cardputer_zero_app_shell_smoke
             COMMAND trailmate_linux_cardputer_zero_app_shell_smoke)

    add_executable(trailmate_linux_cardputer_zero_page_manifest_smoke
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_presentation/tests/test_page_manifest.cpp")
    target_link_libraries(trailmate_linux_cardputer_zero_page_manifest_smoke
        PRIVATE trailmate_linux_cardputer_zero_shell)
    add_test(NAME trailmate_linux_cardputer_zero_page_manifest_smoke
             COMMAND trailmate_linux_cardputer_zero_page_manifest_smoke)

    add_executable(trailmate_linux_cardputer_zero_menu_profile_smoke
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/tests/test_cardputer_zero_menu_profile.cpp"
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/menu/menu_profile.cpp")
    target_include_directories(trailmate_linux_cardputer_zero_menu_profile_smoke
        PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/tests/stubs"
            "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/include")
    target_compile_definitions(trailmate_linux_cardputer_zero_menu_profile_smoke
        PRIVATE TRAIL_MATE_CARDPUTER_ZERO_LINUX=1)
    target_compile_features(trailmate_linux_cardputer_zero_menu_profile_smoke
        PRIVATE cxx_std_17)
    add_test(NAME trailmate_linux_cardputer_zero_menu_profile_smoke
             COMMAND trailmate_linux_cardputer_zero_menu_profile_smoke)
    add_executable(trailmate_linux_cardputer_cap_test
        tests/linux_cardputer_cap_test.cpp
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/cardputer_cap.cpp")
    target_include_directories(trailmate_linux_cardputer_cap_test PRIVATE
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include")
    target_compile_features(trailmate_linux_cardputer_cap_test PRIVATE cxx_std_17)
    target_compile_options(trailmate_linux_cardputer_cap_test PRIVATE -UNDEBUG)
    target_link_libraries(trailmate_linux_cardputer_cap_test PRIVATE Threads::Threads)
    add_test(NAME trailmate_linux_cardputer_cap COMMAND trailmate_linux_cardputer_cap_test)
    add_executable(trailmate_linux_cardputer_zero_widgets_test tests/linux_cardputer_zero_widgets_test.cpp)
    target_link_libraries(trailmate_linux_cardputer_zero_widgets_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_definitions(trailmate_linux_cardputer_zero_widgets_test PRIVATE TRAIL_MATE_CARDPUTER_ZERO_LINUX=1)
    target_compile_options(trailmate_linux_cardputer_zero_widgets_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_cardputer_zero_widgets COMMAND trailmate_linux_cardputer_zero_widgets_test)
    add_executable(trailmate_cardputer_zero_recent_chat_test tests/linux_cardputer_zero_recent_chat_test.cpp)
    target_link_libraries(trailmate_cardputer_zero_recent_chat_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_definitions(trailmate_cardputer_zero_recent_chat_test PRIVATE TRAIL_MATE_CARDPUTER_ZERO_LINUX=1)
    target_compile_options(trailmate_cardputer_zero_recent_chat_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_cardputer_zero_recent_chat COMMAND trailmate_cardputer_zero_recent_chat_test)
    set_tests_properties(trailmate_cardputer_zero_recent_chat PROPERTIES TIMEOUT 30)
    add_executable(trailmate_cardputer_zero_chat_metadata_test "${TRAIL_MATE_REPO_ROOT}/modules/core_chat/tests/test_chat_message_ledger.cpp")
    target_link_libraries(trailmate_cardputer_zero_chat_metadata_test PRIVATE trailmate_cardputer_zero_linux_common)
    target_compile_options(trailmate_cardputer_zero_chat_metadata_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_cardputer_zero_chat_metadata COMMAND trailmate_cardputer_zero_chat_metadata_test)
    set_tests_properties(trailmate_cardputer_zero_chat_metadata PROPERTIES TIMEOUT 30)
    add_executable(trailmate_linux_cardputer_zero_chat_keyboard_test tests/linux_cardputer_zero_chat_keyboard_test.cpp)
    target_link_libraries(trailmate_linux_cardputer_zero_chat_keyboard_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_definitions(trailmate_linux_cardputer_zero_chat_keyboard_test PRIVATE TRAIL_MATE_CARDPUTER_ZERO_LINUX=1)
    target_compile_options(trailmate_linux_cardputer_zero_chat_keyboard_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_cardputer_zero_chat_keyboard COMMAND trailmate_linux_cardputer_zero_chat_keyboard_test)
    add_executable(trailmate_linux_evdev_exit_test tests/linux_evdev_exit_test.cpp
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/rpi/src/platform/device/evdev_input.cpp")
    target_include_directories(trailmate_linux_evdev_exit_test PRIVATE
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/rpi/src"
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src")
    target_compile_features(trailmate_linux_evdev_exit_test PRIVATE cxx_std_20)
    target_compile_options(trailmate_linux_evdev_exit_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_evdev_exit COMMAND trailmate_linux_evdev_exit_test)
    add_executable(trailmate_linux_keyboard_modal_test tests/linux_keyboard_modal_navigation_test.cpp)
    target_link_libraries(trailmate_linux_keyboard_modal_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_definitions(trailmate_linux_keyboard_modal_test PRIVATE TRAIL_MATE_CARDPUTER_ZERO_LINUX=1)
    target_compile_options(trailmate_linux_keyboard_modal_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_keyboard_modal COMMAND trailmate_linux_keyboard_modal_test)
    add_test(NAME trailmate_linux_active_map_shutdown COMMAND trailmate_linux_keyboard_modal_test --shutdown-active-map)
    add_executable(trailmate_linux_team_capability_test tests/linux_team_capability_test.cpp)
    add_executable(trailmate_linux_cardputer_softkeys_test tests/linux_cardputer_softkeys_test.cpp)
    target_link_libraries(trailmate_linux_cardputer_softkeys_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_definitions(trailmate_linux_cardputer_softkeys_test PRIVATE TRAIL_MATE_CARDPUTER_ZERO_LINUX=1)
    target_compile_options(trailmate_linux_cardputer_softkeys_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_cardputer_softkeys COMMAND trailmate_linux_cardputer_softkeys_test)
    set_tests_properties(trailmate_linux_cardputer_softkeys PROPERTIES TIMEOUT 40)
    add_executable(trailmate_linux_contacts_team_visibility_test tests/linux_contacts_team_visibility_test.cpp)
    target_link_libraries(trailmate_linux_contacts_team_visibility_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_options(trailmate_linux_contacts_team_visibility_test PRIVATE -UNDEBUG)
    add_test(NAME trailmate_linux_contacts_team_visibility COMMAND trailmate_linux_contacts_team_visibility_test)
    set_tests_properties(trailmate_linux_contacts_team_visibility PROPERTIES TIMEOUT 30)
    add_executable(trailmate_linux_team_espnow_hardware_test tests/linux_team_espnow_hardware_test.cpp)
    target_link_libraries(trailmate_linux_team_espnow_hardware_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_definitions(trailmate_linux_team_espnow_hardware_test PRIVATE TRAIL_MATE_CARDPUTER_ZERO_LINUX=1)
    target_compile_options(trailmate_linux_team_espnow_hardware_test PRIVATE -UNDEBUG)
    add_executable(trailmate_linux_team_native_storage_crypto_test tests/linux_team_native_storage_crypto_test.cpp)
    target_link_libraries(trailmate_linux_team_native_storage_crypto_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_options(trailmate_linux_team_native_storage_crypto_test PRIVATE -UNDEBUG)
    if(TARGET OpenSSL::Crypto)
        add_test(NAME trailmate_linux_team_native_storage_crypto COMMAND trailmate_linux_team_native_storage_crypto_test)
        add_executable(trailmate_linux_team_presence_test tests/linux_team_presence_test.cpp)
        target_link_libraries(trailmate_linux_team_presence_test PRIVATE trailmate_cardputer_zero_ui_shell)
        target_compile_options(trailmate_linux_team_presence_test PRIVATE -UNDEBUG)
        add_test(NAME trailmate_linux_team_presence COMMAND trailmate_linux_team_presence_test)
        add_executable(trailmate_linux_meshtastic_repeater_test tests/linux_meshtastic_repeater_test.cpp)
        target_link_libraries(trailmate_linux_meshtastic_repeater_test PRIVATE trailmate_cardputer_zero_ui_shell)
        target_compile_options(trailmate_linux_meshtastic_repeater_test PRIVATE -UNDEBUG)
        add_test(NAME trailmate_linux_meshtastic_repeater COMMAND trailmate_linux_meshtastic_repeater_test)
        add_executable(trailmate_linux_team_position_store_test tests/linux_team_position_store_test.cpp)
        target_link_libraries(trailmate_linux_team_position_store_test PRIVATE trailmate_cardputer_zero_ui_shell)
        target_compile_options(trailmate_linux_team_position_store_test PRIVATE -UNDEBUG)
        add_test(NAME trailmate_linux_team_position_store COMMAND trailmate_linux_team_position_store_test)
    endif()
    target_link_libraries(trailmate_linux_team_capability_test PRIVATE trailmate_cardputer_zero_ui_shell)
    target_compile_definitions(trailmate_linux_team_capability_test PRIVATE TRAIL_MATE_CARDPUTER_ZERO_LINUX=1)
    target_compile_options(trailmate_linux_team_capability_test PRIVATE -UNDEBUG)
    foreach(team_mode IN ITEMS local mesh demo)
        add_test(NAME trailmate_linux_team_${team_mode} COMMAND trailmate_linux_team_capability_test ${team_mode})
    endforeach()
    foreach(sensor_test IN ITEMS heading iio)
        if(sensor_test STREQUAL "heading")
            set(sensor_test_source tests/linux_cardputer_heading_test.cpp)
        else()
            set(sensor_test_source "${TRAIL_MATE_REPO_ROOT}/apps/linux_lvgl/tests/linux_iio_sensors_test.cpp")
        endif()
        add_executable(trailmate_linux_cardputer_${sensor_test}_test "${sensor_test_source}"
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/linux/iio_sensors.cpp"
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/platform/ui/orientation_runtime.cpp")
        target_include_directories(trailmate_linux_cardputer_${sensor_test}_test PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/include"
            "${TRAIL_MATE_REPO_ROOT}/modules/core_sys/include")
        target_compile_features(trailmate_linux_cardputer_${sensor_test}_test PRIVATE cxx_std_17)
        target_compile_options(trailmate_linux_cardputer_${sensor_test}_test PRIVATE -UNDEBUG)
        target_link_libraries(trailmate_linux_cardputer_${sensor_test}_test PRIVATE Threads::Threads)
        add_test(NAME trailmate_linux_cardputer_${sensor_test} COMMAND trailmate_linux_cardputer_${sensor_test}_test)
    endforeach()
    add_executable(trailmate_linux_framebuffer_present_test tests/linux_framebuffer_present_test.cpp
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/rpi/src/platform/device/linux_framebuffer_platform.cpp"
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/rpi/src/platform/device/evdev_input.cpp"
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/core/canvas.cpp")
    target_include_directories(trailmate_linux_framebuffer_present_test PRIVATE
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/rpi/src"
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src")
    target_compile_features(trailmate_linux_framebuffer_present_test PRIVATE cxx_std_20)
    target_compile_options(trailmate_linux_framebuffer_present_test PRIVATE -UNDEBUG)
    target_link_options(trailmate_linux_framebuffer_present_test PRIVATE -Wl,--wrap=ioctl)
    add_test(NAME trailmate_linux_framebuffer_present COMMAND trailmate_linux_framebuffer_present_test)

    add_executable(trailmate_linux_cardputer_zero_page_profile_smoke
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/tests/test_cardputer_zero_page_profile.cpp"
        "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/src/ui/page/page_profile.cpp")
    target_include_directories(trailmate_linux_cardputer_zero_page_profile_smoke
        PRIVATE
            "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/tests/stubs"
            "${TRAIL_MATE_REPO_ROOT}/modules/ui_shared/include")
    target_compile_definitions(trailmate_linux_cardputer_zero_page_profile_smoke
        PRIVATE TRAIL_MATE_CARDPUTER_ZERO_LINUX=1)
    target_compile_features(trailmate_linux_cardputer_zero_page_profile_smoke
        PRIVATE cxx_std_17)
    add_test(NAME trailmate_linux_cardputer_zero_page_profile_smoke
             COMMAND trailmate_linux_cardputer_zero_page_profile_smoke)

    add_executable(trailmate_linux_cardputer_zero_business_wiring_smoke
        tests/linux_cardputer_zero_business_wiring_smoke.cpp)
    target_compile_features(trailmate_linux_cardputer_zero_business_wiring_smoke
        PRIVATE cxx_std_17)
    add_test(NAME trailmate_linux_cardputer_zero_business_wiring_smoke
             COMMAND trailmate_linux_cardputer_zero_business_wiring_smoke
                     "${TRAIL_MATE_REPO_ROOT}")

    add_executable(trailmate_linux_cardputer_zero_packaging_smoke
        tests/linux_cardputer_zero_packaging_smoke.cpp)
    target_compile_features(trailmate_linux_cardputer_zero_packaging_smoke
        PRIVATE cxx_std_17)
    add_test(NAME trailmate_linux_cardputer_zero_packaging_smoke
             COMMAND trailmate_linux_cardputer_zero_packaging_smoke
                     "${TRAIL_MATE_REPO_ROOT}")
    if(TARGET trailmate_cardputer_zero_ui_shell AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
        trailmate_add_linux_font_validation(trailmate_cardputer_zero_rich_font_test
            trailmate_cardputer_zero_ui_shell)
    endif()
endif()
