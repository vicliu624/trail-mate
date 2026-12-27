#pragma once
#include "lvgl.h"
#include <string>

void tracker_fixture();
int tracker_probe(int field = 0);
lv_point_t tracker_point(int control);
std::string tracker_data();
