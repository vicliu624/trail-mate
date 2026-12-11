include_guard(GLOBAL)
include(FetchContent)

# Keep this published release aligned with both PlatformIO dependency pins.
# The upstream archive includes its MIT license and third-party provenance.
set(TRAILMATE_TMAP_VERSION "0.3.0")
set(TRAILMATE_TMAP_COMMIT "967a3feb91f19563d35f24251eb9862c6dde779f")
set(TRAILMATE_TMAP_ARCHIVE_SHA256 "c8b70d0c3b8864d1efc6882842408593e9c014f76f92d3f13e1a18d852a3d4d7")

function(trailmate_add_tmap)
    if(TARGET tmap::tmap)
        return()
    endif()
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    set(TMAP_BUILD_TESTS OFF CACHE BOOL "Build SDK tests" FORCE)
    set(TMAP_BUILD_EXAMPLES OFF CACHE BOOL "Build SDK desktop examples" FORCE)
    set(TMAP_NATIVE_FILE OFF CACHE BOOL "Use application file adapters" FORCE)
    set(TMAP_INSTALL_TOOLS OFF CACHE BOOL "Do not install SDK host producer tools" FORCE)
    set(TMAP_EMBEDDED_CHECKS ON CACHE BOOL "No exceptions/RTTI; bounded stack reports" FORCE)
    FetchContent_Declare(trailmate_tmap
        URL "https://github.com/vicliu624/tmap/releases/download/v${TRAILMATE_TMAP_VERSION}/tmap-${TRAILMATE_TMAP_VERSION}-source.tar.gz"
        URL_HASH "SHA256=${TRAILMATE_TMAP_ARCHIVE_SHA256}")
    # ESP-IDF adds its runtime through directory-level link_libraries(). Keep
    # those private platform dependencies out of the portable SDK's exports,
    # then restore them for the application's subsequent targets.
    get_directory_property(trailmate_tmap_parent_links LINK_LIBRARIES)
    set_property(DIRECTORY PROPERTY LINK_LIBRARIES "")
    FetchContent_MakeAvailable(trailmate_tmap)
    set_property(DIRECTORY PROPERTY LINK_LIBRARIES "${trailmate_tmap_parent_links}")
endfunction()
