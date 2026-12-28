#pragma once

#include "peer.h"

namespace communication::business
{
// History may be readable without permission to compose. A contact launch
// also carries the identity selected before the application changed pages.
enum class ConversationMode : uint8_t
{
    History,
    Compose
};

struct ConversationRequest
{
    ConversationId id{};
    ConversationMode mode = ConversationMode::History;
    PeerKey peer{};

    bool hasPeer() const { return peer.protocol != ChatProtocolKind::None || peer.size != 0; }

    bool isValid() const
    {
        if (!id.isValid() || id.protocol == ChatProtocolKind::Mixed ||
            (mode != ConversationMode::History && mode != ConversationMode::Compose)) return false;
        return !hasPeer() || (peer.isValid() && peer.protocol == id.protocol &&
                              (id.kind == ConversationKind::DirectPeer || id.kind == ConversationKind::Team));
    }
};

static_assert(sizeof(ConversationRequest) <= 72);
} // namespace communication::business
