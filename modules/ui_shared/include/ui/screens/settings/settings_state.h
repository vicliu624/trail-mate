/**
 * @file settings_state.h
 * @brief Settings UI state and data
 */

#pragma once

#include "lvgl.h"
#include "ui/screens/settings/settings_data.h"
#include "ui/widgets/top_bar.h"
#include <cstddef>
#include <cstdint>

namespace settings::ui
{

struct ItemWidget
{
    const SettingItem* def = nullptr;
    lv_obj_t* btn = nullptr;
    lv_obj_t* value_label = nullptr;
};

struct UiState
{
    lv_obj_t* parent = nullptr;
    lv_obj_t* root = nullptr;
    lv_obj_t* content = nullptr;
    lv_obj_t* filter_panel = nullptr;
    lv_obj_t* list_panel = nullptr;
    // The scrolling panel remains stable. Rebuilt list content is constructed
    // in a hidden sibling and swapped only after it is complete, so settings
    // updates never clear the user-visible container.
    lv_obj_t* list_content = nullptr;
    lv_obj_t* visible_list_content = nullptr;
    lv_obj_t* list_back_btn = nullptr;
    ::ui::widgets::TopBar top_bar;
#if defined(TRAIL_MATE_LINUX_APRS)
    lv_obj_t* filter_buttons[9]{};
#else
    lv_obj_t* filter_buttons[8]{};
#endif
    size_t filter_count = 0;
    ItemWidget item_widgets[64]{};
    size_t item_count = 0;
    int current_category = 0;

    // Modals
    lv_obj_t* modal_root = nullptr;
    lv_group_t* modal_group = nullptr;
    lv_obj_t* modal_textarea = nullptr;
    lv_obj_t* modal_error = nullptr;
    const SettingItem* editing_item = nullptr;
    ItemWidget* editing_widget = nullptr;
};

extern SettingsData g_settings;
extern UiState g_state;

} // namespace settings::ui
