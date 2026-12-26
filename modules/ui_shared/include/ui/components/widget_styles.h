#pragma once

#include "lvgl.h"
#include "ui/theme/widget_palette.h"

namespace ui::components::widget_styles
{

void init_once();

void apply_menu_panel(lv_obj_t* obj);
void apply_panel_main(lv_obj_t* obj);
void apply_container_main(lv_obj_t* obj);

void apply_btn_basic(lv_obj_t* btn);
void apply_btn_filter(lv_obj_t* btn);
void apply_list_item(lv_obj_t* item);

void apply_label_primary(lv_obj_t* label);
void apply_label_muted(lv_obj_t* label);
void apply_label_accent(lv_obj_t* label);

} // namespace ui::components::widget_styles
