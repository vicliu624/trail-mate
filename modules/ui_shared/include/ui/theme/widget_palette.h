#pragma once

#include <cstdint>

// RGB values for the warm LVGL widget palette, independent of display layout.
namespace ui::theme::widgets
{
inline constexpr uint32_t kSurfaceBg = 0xF6E6C6;
inline constexpr uint32_t kMainPanelBg = 0xFAF0D8;
inline constexpr uint32_t kBorder = 0xE7C98F;
inline constexpr uint32_t kAccent = 0xEBA341;
inline constexpr uint32_t kTextPrimary = 0x6B4A1E;
inline constexpr uint32_t kTextMuted = 0x8A6A3A;
} // namespace ui::theme::widgets
