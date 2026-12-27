#pragma once
#include "sys/clock.h"
#include <lvgl.h>

struct RadioControls
{
    lv_obj_t* primary;
    lv_obj_t* level;
    lv_obj_t* action;
    lv_obj_t* meter;
    lv_obj_t* picture;
    bool active;
};

RadioControls walkie_controls();
RadioControls sstv_controls();
