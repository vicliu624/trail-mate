#pragma once

#include "ui/theme/data_color.h"
#include "ui/theme/renderer.h"

// Include in exactly one translation unit. GNU ld --wrap redirects calls
// across LVGL translation units without patching a downloaded dependency.
extern "C"
{
    void __real_lv_obj_init_draw_rect_dsc(lv_obj_t*, lv_part_t, lv_draw_rect_dsc_t*);
    void __real_lv_obj_init_draw_label_dsc(lv_obj_t*, lv_part_t, lv_draw_label_dsc_t*);
    void __real_lv_obj_init_draw_line_dsc(lv_obj_t*, lv_part_t, lv_draw_line_dsc_t*);
    void __real_lv_obj_init_draw_arc_dsc(lv_obj_t*, lv_part_t, lv_draw_arc_dsc_t*);

    void __wrap_lv_obj_init_draw_rect_dsc(lv_obj_t* obj, lv_part_t part, lv_draw_rect_dsc_t* dsc)
    {
        __real_lv_obj_init_draw_rect_dsc(obj, part, dsc);
        if (auto* active = ui::skin::active_console(); active && !lv_obj_has_flag(obj, ui::skin::kDataColor))
            ui::skin::console_rect(active->colors, active->paper, obj, part, *dsc);
    }

    void __wrap_lv_obj_init_draw_label_dsc(lv_obj_t* obj, lv_part_t part, lv_draw_label_dsc_t* dsc)
    {
        __real_lv_obj_init_draw_label_dsc(obj, part, dsc);
        auto* active = ui::skin::active_console();
        if (active && !active->paper && !lv_obj_has_flag(obj, ui::skin::kDataColor))
            ui::skin::console_label(active->colors, *dsc);
    }

    void __wrap_lv_obj_init_draw_line_dsc(lv_obj_t* obj, lv_part_t part, lv_draw_line_dsc_t* dsc)
    {
        __real_lv_obj_init_draw_line_dsc(obj, part, dsc);
        auto* active = ui::skin::active_console();
        if (active && !active->paper && dsc->opa > LV_OPA_MIN && dsc->width)
            dsc->color = ui::skin::color(ui::skin::foreground(active->colors, dsc->color));
    }

    void __wrap_lv_obj_init_draw_arc_dsc(lv_obj_t* obj, lv_part_t part, lv_draw_arc_dsc_t* dsc)
    {
        __real_lv_obj_init_draw_arc_dsc(obj, part, dsc);
        auto* active = ui::skin::active_console();
        if (active && !active->paper)
            dsc->color = ui::skin::color(part == LV_PART_INDICATOR ? active->colors.accent : active->colors.rule);
    }
}
