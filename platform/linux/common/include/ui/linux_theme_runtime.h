#pragma once

#include <string_view>

namespace trailmate::linux_ui
{
// Call once before the first LVGL boot frame. Empty means built-in only.
void bindLinuxTheme(std::string_view target);
} // namespace trailmate::linux_ui
