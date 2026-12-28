#pragma once

#include "ui/screens/chat/chat_page_shell.h"
#include "ui_presentation/chat/conversation_provider.h"

namespace chat::ui::runtime
{

bool is_available();
void enter(const shell::Host* host, lv_obj_t* parent);
void exit(lv_obj_t* parent);
lv_obj_t* get_container();
bool isReading(const ::ui::chat::ConversationId& target);
void refreshCommittedMessages();

// The same handoff works when Chat is visible or must be launched.
bool openChat(const ::ui::chat::ConversationRequest& request);
bool openConversation(const ::ui::chat::ConversationId& conversation);

} // namespace chat::ui::runtime
