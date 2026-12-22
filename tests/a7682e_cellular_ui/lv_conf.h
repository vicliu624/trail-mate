#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16
#define LV_DPI_DEF 130
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB
#define LV_USE_OS LV_OS_NONE
#define LV_USE_DRAW_SW 1
#define LV_USE_LODEPNG 1
#define LV_USE_THORVG_INTERNAL 0
#define LV_FONT_CUSTOM_DECLARE LV_FONT_DECLARE(tdeck_pro_unifont_16) extern lv_font_t tdeck_pro_ui_font_16;
#define LV_FONT_DEFAULT &tdeck_pro_ui_font_16

#endif
