#include "ui/widgets/toast/toast_widget.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

namespace
{
lv_obj_t* toast = nullptr;
lv_obj_t* original_focus = nullptr;
const char* message = nullptr;

lv_obj_t* keyboard_focus()
{
    for (auto* device = lv_indev_get_next(nullptr); device; device = lv_indev_get_next(device))
    {
        if (lv_indev_get_type(device) != LV_INDEV_TYPE_KEYPAD) continue;
        auto* group = lv_indev_get_group(device);
        if (group) return lv_group_get_focused(group);
    }
    return nullptr;
}
} // namespace

// Fixed slot 80 is a widget, not a standalone screen or a layout lookup.
// Exercise the same production overload used by the compact parity fixture.
void toast_fixture(const std::string& state)
{
    using ui::widgets::Toast;
    assert(state == "info" || state == "success" || state == "error");
    const auto type = state == "info" ? Toast::Type::Info : state == "success" ? Toast::Type::Success
                                                                               : Toast::Type::Error;
    message = state == "info" ? "Trail map" : state == "success" ? "Location updated"
                                                                 : "GPS unavailable";
    auto* screen = lv_screen_active();
    const auto count = lv_obj_get_child_count(screen);
    original_focus = keyboard_focus();
    Toast::show(screen, message, type);
    assert(lv_obj_get_child_count(screen) == count + 1);
    toast = lv_obj_get_child(screen, count);
}

// Call after the regular frame settling interval and before saving the frame.
void check_toast()
{
    using ui::widgets::Toast;
    assert(toast && lv_obj_is_valid(toast) && lv_obj_is_visible(toast));
    assert(lv_obj_get_style_bg_opa(toast, LV_PART_MAIN) == LV_OPA_90);
    assert(lv_obj_get_child_count(toast) == 1);
    auto* label = lv_obj_get_child(toast, 0);
    assert(lv_obj_check_type(label, &lv_label_class) && lv_obj_is_visible(label));
    assert(!std::strcmp(lv_label_get_text(label), message));
    assert(keyboard_focus() == original_focus);
    lv_area_t area{}, screen{};
    lv_obj_get_coords(toast, &area);
    lv_obj_get_coords(lv_screen_active(), &screen);
    assert(area.x1 >= screen.x1 && area.x2 <= screen.x2 && area.y1 >= screen.y1);
    assert(area.y2 == screen.y2 + Toast::defaults().y_offset);
    std::printf("Toast widget: %s at %d,%d,%d,%d, focus unchanged\n",
                message, area.x1, area.y1, area.x2, area.y2);
}
