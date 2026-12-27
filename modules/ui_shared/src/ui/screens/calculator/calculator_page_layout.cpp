#include "ui/screens/calculator/calculator_page_layout.h"

#include "ui/theme/layout.h"
#include "ui/top_bar_metrics.h"
#include <algorithm>

namespace calculator::ui::layout
{
namespace
{

constexpr lv_coord_t kPagerFallbackWidth = 480;
constexpr lv_coord_t kPagerFallbackHeight = 222;
constexpr lv_coord_t kLargeTouchMaximumContentWidth = 860;

lv_coord_t dimensionOrFallback(lv_obj_t* parent, bool width)
{
    const lv_coord_t dimension = parent ? (width ? lv_obj_get_width(parent) : lv_obj_get_height(parent)) : 0;
    if (dimension > 0)
    {
        return dimension;
    }
    return width ? kPagerFallbackWidth : kPagerFallbackHeight;
}

} // namespace

Geometry resolve(lv_obj_t* parent)
{
    Geometry geometry{};
    geometry.width = dimensionOrFallback(parent, true);
    geometry.height = dimensionOrFallback(parent, false);

    const bool deck_compact = geometry.width <= 360;
    geometry.large_touch = !deck_compact && geometry.height >= 300;
    geometry.outer_margin = deck_compact ? 6 : (geometry.large_touch ? 18 : 7);
    geometry.content_width = geometry.large_touch
                                 ? std::min<lv_coord_t>(geometry.width - geometry.outer_margin * 2,
                                                        kLargeTouchMaximumContentWidth)
                                 : geometry.width;
    geometry.content_x = (geometry.width - geometry.content_width) / 2;
    geometry.top_bar_height = ::ui::kUnifiedTopBarHeight;
    geometry.display_y = geometry.top_bar_height + 4;
    geometry.display_height = deck_compact ? 48 : (geometry.large_touch ? 74 : 52);
    geometry.function_y = geometry.display_y + geometry.display_height + 4;
    geometry.function_height = deck_compact ? 20 : (geometry.large_touch ? 30 : 23);
    geometry.function_gap = geometry.large_touch ? 5 : 3;
    geometry.keypad_y = geometry.function_y + geometry.function_height + 4;
    geometry.keypad_gap = geometry.large_touch ? 5 : 2;
    geometry.footer_height = geometry.large_touch ? 18 : 12;

    const lv_coord_t usable_height = std::max<lv_coord_t>(
        5,
        geometry.height - geometry.keypad_y - geometry.footer_height - 4 - geometry.keypad_gap * 4);
    geometry.keypad_button_height = std::max<lv_coord_t>(
        deck_compact ? 17 : (geometry.large_touch ? 24 : 17), usable_height / 5);
    geometry.footer_y = geometry.keypad_y + geometry.keypad_button_height * 5 + geometry.keypad_gap * 4 + 3;
    // Short keyboard displays still expose every scientific/keypad action.
    // Keep the input area usable rather than clipping the final keypad rows.
    if (geometry.height < 200)
    {
        geometry.display_height = 36;
        geometry.function_y = geometry.display_y + geometry.display_height + 2;
        geometry.function_height = 16;
        geometry.keypad_y = geometry.function_y + geometry.function_height + 2;
        geometry.keypad_gap = 1;
        geometry.keypad_button_height = std::max<lv_coord_t>(12,
                                                             (geometry.height - geometry.keypad_y - geometry.footer_height - 7) / 5);
        geometry.footer_y = geometry.keypad_y + geometry.keypad_button_height * 5 + 7;
    }
    const auto plan = ::ui::skin::layout(::ui::skin::Route::Calculator);
    if (!plan.native())
    {
        const auto top = geometry.top_bar_height;
        const auto key_gap = geometry.keypad_y - geometry.function_y - geometry.function_height;
        const auto keys = geometry.function_height + key_gap + geometry.keypad_button_height * 5 +
                          geometry.keypad_gap * 4;
        const auto bottom = geometry.height - geometry.footer_height;
        const auto margin = std::max<lv_coord_t>(0, (bottom - top - keys - geometry.display_height - plan.gap()) / 2);
        geometry.display_height = std::min<lv_coord_t>(geometry.display_height, bottom - top - keys - plan.gap());
        geometry.display_y = top + margin + (plan.reverse() ? keys + plan.gap() : 0);
        geometry.function_y = top + margin + (plan.reverse() ? 0 : geometry.display_height + plan.gap());
        geometry.keypad_y = geometry.function_y + geometry.function_height + key_gap;
        geometry.footer_y = bottom;
    }
    return geometry;
}

} // namespace calculator::ui::layout
