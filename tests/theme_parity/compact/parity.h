#pragma once
#include "lvgl.h"

namespace parity
{
void start();
lv_display_t* display(int width, int height);
void frame(const char* route, const char* state);
} // namespace parity
