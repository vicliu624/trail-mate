#pragma once

#include "ui_presentation/chat/chat_message_ref.h"
#include "ui_presentation/common/fixed_text.h"

namespace ui::team_presentation
{

struct TeamRichPayloadDisplay
{
    ui::chat::MessageKind kind = ui::chat::MessageKind::Unsupported;
    ui::FixedText<32> title;
    ui::FixedText<160> summary;
    ui::FixedText<32> badge;
};

} // namespace ui::team_presentation
