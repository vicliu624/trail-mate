#pragma once

#include "ui_presentation/chat/chat_workspace_snapshot.h"
#include <string>

namespace ui::presentation_sources
{
// Isolate the contact database. The sender projection has its own tests.
template <class = void>
struct ChatSenderSource
{
    static std::string voice(bool outgoing, uint32_t) { return outgoing ? "Self" : "Robin"; }
    template <class Unknown>
    static std::string message(const ui::chat::MessageRow& row, const std::string&, Unknown)
    {
        return row.sender_label.c_str();
    }
};
} // namespace ui::presentation_sources
