#pragma once

#include "lvgl.h"
#include "ui/theme/layout.h"

namespace settings::ui::modal_layout
{

// Keep the heading fixed for editors and details. A reset confirmation
// moves its heading and warning together, with Cancel still focused first.
inline void arrange(lv_obj_t* panel, lv_obj_t* actions, ::ui::skin::Route route)
{
    using ::ui::skin::Route;
    const auto plan = ::ui::skin::layout(route);
    if (plan.native()) return;

    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(panel, plan.gap(), LV_PART_MAIN);
    if (route == Route::SettingsDetail)
    {
        // Diagnostics can wrap to more lines than the compact panel fits.
        lv_obj_add_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(panel, LV_DIR_VER);
    }
    // Secret follows the shared touch editor contract, with actions first.
    if (plan.reverse() != (route == Route::Secret))
        lv_obj_move_to_index(actions, route == Route::SettingsConfirm ? 0 : 1);
}

inline void choices(lv_obj_t* list, lv_obj_t* back, ::ui::skin::Route route)
{
    const auto plan = ::ui::skin::layout(route);
    if (plan.native()) return;
    lv_obj_set_style_pad_row(list, plan.gap(), LV_PART_MAIN);
    if (plan.reverse()) lv_obj_move_to_index(back, 0);
}

inline lv_coord_t origin(lv_obj_t* content, lv_coord_t header_height)
{
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_LAYOUT_TEST)
    if (content && lv_obj_get_index(content) == 0) return 0;
#else
    (void)content;
#endif
    return header_height;
}

// On compact screens Menu is another sibling below the header. Keep Back
// outside the overlay while the overlay intercepts taps on that menu.
inline void reserve_header(lv_obj_t* content, lv_obj_t* top_bar, bool opening)
{
    if (top_bar && origin(content, 1) == 0)
        lv_obj_move_to_index(lv_obj_get_parent(top_bar), opening ? -1 : 1);
}

} // namespace settings::ui::modal_layout
