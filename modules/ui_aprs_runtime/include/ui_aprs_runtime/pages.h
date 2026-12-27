#pragma once
#include "lvgl.h"
#include "radio_aprs/communication_types.h"

namespace ui::aprs_runtime
{
bool openSettings(lv_obj_t* parent);
bool openRadio(lv_obj_t* parent);
bool openNodeInfo(lv_obj_t* parent, const communication::AprsStationId& station);
bool openPositionInfo(lv_obj_t* parent, const communication::PositionView& position);
// A Messages row owns both ends of the historical conversation. A contact
// opened outside Messages starts a conversation with the current station.
bool openContactActions(lv_obj_t* parent, const communication::ContactView& contact,
                        const communication::ConversationKey* conversation = nullptr);
bool openConversation(lv_obj_t* parent, const communication::AprsStationId& station);
bool openConversation(lv_obj_t* parent, const communication::ConversationKey& conversation);
void close();
} // namespace ui::aprs_runtime
