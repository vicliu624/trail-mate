#pragma once

#include "ui/app_runtime.h"

// The shell owns the application tile's user data. Keep the role on the
// tile itself so deleting it also removes the binding without a callback.
inline void mark_app_panel(lv_obj_t* panel)
{
    if (panel) lv_obj_set_user_data(panel, main_screen);
}

// Share this cold path across runtime transitions and the call overlay.
#if defined(__GNUC__)
__attribute__((noinline))
#endif
inline lv_obj_t*
ui_app_panel()
{
    if (!main_screen || !lv_obj_is_valid(main_screen) ||
        !lv_obj_check_type(main_screen, &lv_tileview_class)) return nullptr;
    const auto count = lv_obj_get_child_count(main_screen);
    for (uint32_t i = 0; i < count; ++i)
    {
        auto* tile = lv_obj_get_child(main_screen, i);
        if (lv_obj_get_user_data(tile) == main_screen &&
            lv_obj_check_type(tile, &lv_tileview_tile_class)) return tile;
    }
    return nullptr;
}
