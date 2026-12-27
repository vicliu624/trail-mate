#pragma once

#include <cstdint>

namespace ui::skin
{
// TMD1 consists entirely of byte fields. Store only the chosen launcher
// variant. The ID, version, media provider and appearance are independent.
struct Surface
{
    uint8_t fill, ink, stroke, radius, width, sides;
};
struct ChatStyle
{
    uint8_t padding_x, padding_y, gap, shape, meta, align, sender, avatar, width;
};
struct Launcher
{
    uint8_t panel, percent, art, orientation, padding, decoration, meter, dashboard, icon;
};
struct Design
{
    uint8_t hero;
    uint8_t colors[4][3];
    Surface panel, card, focus, pressed, bar, map, incoming, outgoing, unverified, failed, header;
    ChatStyle chat;
    Launcher launcher;
};
static_assert(sizeof(Surface) == 6 && sizeof(ChatStyle) == 9 && sizeof(Launcher) == 9);
static_assert(sizeof(Design) == 97, "Only one launcher may be resident");
constexpr unsigned kDesignBytes = 4 + sizeof(Design) + sizeof(Launcher);
constexpr unsigned kHeroBytes = 12 + 64 * 64 * 3;

#if defined(TRAIL_MATE_THEME_RUNTIME) || defined(TRAIL_MATE_DESIGN_TEST)
const Design* design();
const void* launcher_art();
const void* launcher_logo();
#else
inline constexpr const Design* design()
{
    return nullptr;
}
inline constexpr const void* launcher_art() { return nullptr; }
inline constexpr const void* launcher_logo() { return nullptr; }
#endif
} // namespace ui::skin
