#pragma once

#include "ui/mono/screens/screen_240x320/bottom_controls.h"
#include "ui/mono/screens/screen_240x320/screen_app.h"
#include "ui/theme/layout.h"

namespace ui::mono::screens::screen_240x320::page_layout
{

constexpr ::ui::skin::Route route(PageKind kind)
{
    using ::ui::skin::Route;
    switch (kind)
    {
    case PageKind::Map:
        return Route::MonoMap;
    case PageKind::SkyPlot:
        return Route::MonoSkyPlot;
    case PageKind::Network:
        return Route::MonoNetwork;
    case PageKind::Settings:
        return Route::MonoSettings;
    case PageKind::Tracker:
        return Route::MonoTracker;
    case PageKind::Walkie:
        return Route::MonoWalkie;
    case PageKind::Sstv:
        return Route::MonoSstv;
    case PageKind::UsbStorage:
        return Route::MonoUsbStorage;
    case PageKind::Chat:
        return Route::MonoChat;
    case PageKind::Team:
        return Route::MonoTeam;
    case PageKind::Contacts:
        return Route::MonoContacts;
    case PageKind::Extensions:
        return Route::MonoExtensions;
    case PageKind::ProtocolProbe:
        return Route::MonoProtocolProbe;
    }
    return Route::Invalid;
}

inline lv_obj_t* create_controls(lv_obj_t* root, ::ui::skin::Route page)
{
    const auto plan = ::ui::skin::layout(page);
    if (plan.native()) return bottom_controls::create(root);

    // Keep the 260 px page viewport intact, including the map canvas and
    // editor hit targets. Take the inter-section gap out of the bar insets.
    constexpr int controls_height = 60;
    auto* bar = bottom_controls::create(root, controls_height - plan.gap(), plan.reverse());
    if (plan.reverse())
    {
        // All existing and future page children use the same content origin.
        lv_obj_set_style_pad_top(root, controls_height, LV_PART_MAIN);
        lv_obj_set_y(bar, -controls_height);
    }
    return bar;
}

// Reuse the same bar when a subpage changes its layout. Buttons retain
// their action, group and focus. The caller places the new soft keys next.
inline bool reposition_controls(lv_obj_t* root, lv_obj_t* bar, lv_obj_t* anchor, ::ui::skin::Route page)
{
    const auto plan = ::ui::skin::layout(page);
    constexpr int strip = 60;
    const int height = strip - plan.gap();
    // The shared secret editor lists Submit and Cancel before its field.
    const bool controls_first = !plan.native() && plan.reverse() != (page == ::ui::skin::Route::Secret);
    const int origin = controls_first ? strip : 0;
    if (lv_obj_get_style_pad_top(root, LV_PART_MAIN) == origin &&
        lv_obj_get_style_height(bar, LV_PART_MAIN) == height)
        return false;
    lv_obj_set_style_pad_top(root, origin, LV_PART_MAIN);
    lv_obj_set_height(bar, height);
    lv_obj_set_y(bar, controls_first ? -strip : 320 - height);
    auto* rule = static_cast<lv_obj_t*>(lv_obj_get_user_data(bar));
    lv_obj_align(rule, controls_first ? LV_ALIGN_BOTTOM_MID : LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_y(anchor, (height - 44) / 2);
    return true;
}

} // namespace ui::mono::screens::screen_240x320::page_layout
