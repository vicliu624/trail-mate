# The uConsole package selects the same app and UX as CM0, with its own hardware.
if(NOT TRAIL_MATE_LINUX_UX_PACK STREQUAL "t_display_p4_touch")
    message(FATAL_ERROR "uConsole requires the shared CM0/P4 touch UX")
endif()
if(TRAIL_MATE_LINUX_DASHBOARD_WIDGETS)
    message(FATAL_ERROR "uConsole must be configured with dashboard widgets disabled")
endif()
set(CPACK_PACKAGE_NAME trailmate-uconsole)
if(NOT TRAIL_MATE_TMAP_PRODUCER_DIR)
    message(FATAL_ERROR "uConsole Make TMAP requires the pinned ARM64 TMAP producer directory")
endif()
set(TRAIL_MATE_DEVICE_DEBIAN_DEPENDS "ca-certificates, osmium-tool")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Trail Mate shared CM0 interface for uConsole AIO2")
set(CPACK_DEBIAN_PACKAGE_DESCRIPTION "Trail Mate Linux LVGL application with the shared CM0 interface and uConsole AIO2 hardware profile.")
configure_file("${CMAKE_CURRENT_LIST_DIR}/trailmate-uconsole.in"
    "${CMAKE_CURRENT_BINARY_DIR}/trailmate-uconsole" @ONLY NEWLINE_STYLE UNIX)
install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/trailmate-uconsole"
    DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Runtime)
install(FILES "${CMAKE_CURRENT_LIST_DIR}/device.conf"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/trailmate/devices" RENAME uconsole.conf
    PERMISSIONS ${TRAIL_MATE_DATA_PERMISSIONS} COMPONENT Runtime)
configure_file("${CMAKE_CURRENT_LIST_DIR}/trailmate-uconsole.desktop.in"
    "${CMAKE_CURRENT_BINARY_DIR}/trailmate-uconsole.desktop" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/trailmate-uconsole.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
    PERMISSIONS ${TRAIL_MATE_DATA_PERMISSIONS} COMPONENT Runtime)
install(FILES "${TRAIL_MATE_REPO_ROOT}/LICENSE"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/trailmate-uconsole" RENAME copyright
    PERMISSIONS ${TRAIL_MATE_DATA_PERMISSIONS} COMPONENT Runtime)
