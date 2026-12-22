#pragma once

#include "lvgl.h"

namespace ui::fonts
{
inline void apply_localized_font(lv_obj_t* label, const char*, const lv_font_t* font)
{
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
}

// Keep host layout deterministic without device language packs.
inline void apply_content_font(lv_obj_t* label, const char*, const lv_font_t* font = LV_FONT_DEFAULT)
{
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
}
} // namespace ui::fonts
