#pragma once
#include "lvgl.h"
#include "radio_aprs/communication_types.h"

namespace ui::aprs_runtime
{
bool openSettings(lv_obj_t* parent);
bool openRadio(lv_obj_t* parent);
bool openNodeInfo(lv_obj_t* parent, const communication::AprsStationId& station,
                  const communication::ConversationKey* conversation = nullptr);
bool openPositionInfo(lv_obj_t* parent, const communication::PositionView& position);
bool openContactActions(lv_obj_t* parent, const communication::ContactView& contact);
void close();
} // namespace ui::aprs_runtime
