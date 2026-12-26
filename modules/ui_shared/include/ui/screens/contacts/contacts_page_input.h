/**
 * @file contacts_page_input.h
 * @brief Contacts input for the shared content and popup menu controller
 */

#pragma once

#include "lvgl.h"

void init_contacts_input();
void cleanup_contacts_input();

/**
 * Rebind focusable objects after refresh_ui() rebuilds the current list.
 */
void contacts_input_on_ui_refreshed();

/**
 * Open the category menu or return focus to the contact list.
 */
void contacts_focus_to_filter();
void contacts_focus_to_list();

lv_group_t* contacts_input_get_group();
