#pragma once

#include "lvgl.h"

void geocaching_fixture();
void geocaching_check(unsigned index, bool details = false, bool hint = false, bool saved = false);
lv_point_t geocaching_tap(int target);
bool geocaching_slot(unsigned slot);
