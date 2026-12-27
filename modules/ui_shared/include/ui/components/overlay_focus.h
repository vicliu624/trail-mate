#pragma once

#include "ui/app_runtime.h"

namespace ui::components
{
// Page navigation deliberately clears LVGL's default group to prevent newly
// created widgets from joining the focus order. The keypad stays bound.
class OverlayFocus
{
  public:
    void capture()
    {
        default_ = lv_group_get_default();
        bound_ = default_;
        for (auto* input = lv_indev_get_next(nullptr); input; input = lv_indev_get_next(input))
        {
            const auto type = lv_indev_get_type(input);
            if (type != LV_INDEV_TYPE_KEYPAD && type != LV_INDEV_TYPE_ENCODER) continue;
            if (auto* group = lv_indev_get_group(input))
            {
                bound_ = group;
                if (type == LV_INDEV_TYPE_KEYPAD) break;
            }
        }
        focused_ = bound_ ? lv_group_get_focused(bound_) : nullptr;
        editing_ = bound_ && lv_group_get_editing(bound_);
    }

    // Only the overlay that still owns input may return it to the page.
    bool restore(lv_group_t* owner) const
    {
        if (!owner || lv_group_get_default() != owner) return false;
        auto* group = live(bound_);
        ::set_default_group(group);
        lv_group_set_default(default_ == bound_ ? group : live(default_));
        if (group)
        {
            if (focused_ && lv_obj_is_valid(focused_) && lv_obj_get_group(focused_) == group && lv_group_get_focused(group) != focused_)
                lv_group_focus_obj(focused_);
            lv_group_set_editing(group, editing_);
        }
        return true;
    }

  private:
    static lv_group_t* live(lv_group_t* group)
    {
        if (!group) return nullptr;
        for (uint32_t i = 0; i < lv_group_get_count(); ++i)
            if (lv_group_by_index(i) == group) return group;
        return nullptr;
    }
    lv_group_t* default_ = nullptr;
    lv_group_t* bound_ = nullptr;
    lv_obj_t* focused_ = nullptr;
    bool editing_ = false;
};
} // namespace ui::components
