#pragma once
#include "../../theme_integration/lv_conf.h"

#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_18 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_36 1
#define LV_FONT_MONTSERRAT_48 1
#ifdef ARDUINO_T_DECK_PRO
#define LV_DPI_DEF 130
#define LV_USE_LODEPNG 1
#define LV_USE_FS_POSIX 1
#define LV_FS_POSIX_LETTER 'A'
#define LV_FS_POSIX_PATH ""
#define LV_FONT_CUSTOM_DECLARE LV_FONT_DECLARE(tdeck_pro_unifont_16) extern lv_font_t tdeck_pro_ui_font_16;
#define LV_FONT_DEFAULT &tdeck_pro_ui_font_16
#endif
