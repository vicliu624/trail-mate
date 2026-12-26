#pragma once
#include "lvgl.h"
inline lv_group_t* app_g = nullptr;
inline void set_default_group(lv_group_t* group)
{
    app_g = group;
    lv_group_set_default(group);
}
