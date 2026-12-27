#pragma once

#include "lvgl.h"
#include "ui/theme/presentation.h"

namespace ui::skin
{
const Record* active_console();

// Only the combination marks a data swatch or its text. Other users of
// either LVGL flag keep the normal theme treatment. No per-object storage.
constexpr auto kDataColor = static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_USER_3 | LV_OBJ_FLAG_USER_4);

inline const Palette* data_palette()
{
#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_THEME_TEST) || defined(TRAIL_MATE_DESIGN_TEST)
    const auto* record = active_console();
    if (record && !record->paper) return &record->colors;
#endif
    return nullptr;
}

inline void mark_data_color(lv_obj_t* obj)
{
    if (data_palette()) lv_obj_add_flag(obj, kDataColor);
}

inline uint32_t data_rgb(uint32_t native, Rgb Palette::*role)
{
    const auto* palette = data_palette();
    if (!palette) return native;
    const auto rgb = palette->*role;
    return uint32_t(rgb.r) << 16 | uint32_t(rgb.g) << 8 | rgb.b;
}
} // namespace ui::skin
