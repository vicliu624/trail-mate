/**
 * @file chat_message_list_input.h
 * @brief Input handling for ChatMessageListScreen
 */

#pragma once

#include "ui/components/page_navigation.h"

namespace chat
{
namespace ui
{

class ChatMessageListScreen;

namespace message_list
{
namespace input
{

using Controller = ::ui::components::page_navigation::Controller;

void init(ChatMessageListScreen* screen, Controller* controller);
void cleanup(Controller* controller);
void on_ui_refreshed(Controller* controller);
void focus_filter(Controller* controller);
void focus_list(Controller* controller);

} // namespace input
} // namespace message_list
} // namespace ui
} // namespace chat
