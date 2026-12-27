#pragma once

#include "lvgl.h"

namespace ui::support
{
inline lv_obj_t* item_caption(lv_obj_t* item)
{
    // External menu items can use object data for their own action IDs.
    // Never dereference that value. An unbound single label is unambiguous.
    const auto* bound = lv_obj_get_user_data(item);
    lv_obj_t* only = nullptr;
    const auto count = lv_obj_get_child_count(item);
    unsigned labels = 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        auto* child = lv_obj_get_child(item, i);
        if (!lv_obj_has_class(child, &lv_label_class)) continue;
        if (child == bound) return child;
        only = child;
        ++labels;
    }
    return labels == 1 ? only : nullptr;
}
} // namespace ui::support
