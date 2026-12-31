include_guard(GLOBAL)
include("${TRAIL_MATE_REPO_ROOT}/cmake/TrailMateLinuxThemes.cmake")

# Linux keeps the built-in C assets intact for first boot and recovery. Only
# the C++ UI opts into the shared layout, interaction and Extensions contracts.
function(trailmate_enable_lvgl_themes shell)
    target_sources(${shell} PRIVATE
        "${TRAIL_MATE_REPO_ROOT}/platform/linux/common/src/ui/linux_theme_runtime.cpp")
    target_link_libraries(${shell} PUBLIC trailmate_linux_themes)
    target_compile_definitions(${shell} PUBLIC $<$<COMPILE_LANGUAGE:CXX>:TRAIL_MATE_THEME_RUNTIME=1>)
    foreach(binding IN ITEMS lv_image_set_src lv_obj_init_draw_rect_dsc lv_obj_init_draw_label_dsc
            lv_obj_init_draw_line_dsc lv_obj_init_draw_arc_dsc)
        # Pull the wrapper out of the shell archive even when LVGL is linked later.
        target_link_options(${shell} INTERFACE "LINKER:--wrap=${binding}"
            "LINKER:--undefined=__wrap_${binding}")
    endforeach()
endfunction()
