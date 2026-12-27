#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB
#define LV_USE_OS LV_OS_NONE
#define LV_USE_DRAW_SW 1
#define LV_USE_THORVG_INTERNAL 0
// Match the Arduino display profile, including its file-backed decoder.
#define LV_BIN_DECODER_RAM_LOAD 0
#define LV_IMAGE_HEADER_CACHE_DEF_CNT 16
#define LV_CACHE_DEF_SIZE (256 * 1024)

#endif
