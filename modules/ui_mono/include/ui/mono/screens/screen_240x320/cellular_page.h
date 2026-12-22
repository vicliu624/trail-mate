#pragma once

#include "lvgl.h"

namespace ui::mono::screens::screen_240x320::cellular_page
{

// A reusable 240x320 monochrome cellular UI.  It contains no board identity,
// pin knowledge, transport commands, or persistence implementation.
void enter(lv_obj_t* parent);
void enterMessages(lv_obj_t* parent);
void enterMail(lv_obj_t* parent);
void enterWireless(lv_obj_t* parent);
void exit(lv_obj_t* parent);
// True only while the phone dialer or a numeric editor owns input.
bool wantsNumberKeys();

// Called on the UI thread. Publish changed snapshots even outside the app,
// then service pending interruptions independently of the foreground route.
void refresh();
void serviceAlerts();

} // namespace ui::mono::screens::screen_240x320::cellular_page
