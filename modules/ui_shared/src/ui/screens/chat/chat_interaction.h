#pragma once

#include "ui/theme/layout.h"

namespace chat::ui::interaction
{
// Route-local interaction codes. An absent layout uses the original controls.
enum class Inbox : uint8_t
{
    Default,
    Preview,
    Tiles,
    Ledger
};

enum class Conversation : uint8_t
{
    Default,
    Thread,
    Cards,
    Log
};

inline Inbox inbox()
{
    return static_cast<Inbox>(::ui::skin::layout(::ui::skin::Route::ChatInbox).interaction());
}

inline Conversation conversation()
{
    return static_cast<Conversation>(::ui::skin::layout(::ui::skin::Route::ChatConversation).interaction());
}
} // namespace chat::ui::interaction
