#pragma once

#include "platform/esp/arduino_common/hostlink/hostlink_chat_runtime.h"

namespace hostlink::chat_runtime
{
// Operation 0 must describe the installed backend. Team access is checked
// separately on every read and never inferred from this capability list.
inline constexpr management::Operation kOperations[] = {
    management::Operation::ChatCapabilities, management::Operation::ChatSend,
    management::Operation::ChatSendGet, management::Operation::ChatPeers,
    management::Operation::ChatConversations, management::Operation::ChatHistory,
    management::Operation::TeamHistory};

inline size_t operationCount()
{
    constexpr size_t count = sizeof(kOperations) / sizeof(kOperations[0]);
    static_assert(kOperations[count - 1] == management::Operation::TeamHistory);
    return supported() ? count - (teamHistorySupported() ? 0U : 1U) : 0U;
}

inline bool handles(uint16_t code)
{
    for (auto operation : kOperations)
        if (code == static_cast<uint16_t>(operation)) return true;
    return false;
}
} // namespace hostlink::chat_runtime
