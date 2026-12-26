#pragma once

#include "team/domain/team_types.h"
#include "team/protocol/team_chat.h"

#include <cstddef>
#include <cstdint>

namespace ui::presentation_sources
{

class ITeamChatCommandPort
{
  public:
    virtual ~ITeamChatCommandPort() = default;

    virtual bool setKeysFromPsk(const ::team::TeamId& team_id,
                                uint32_t key_id,
                                const uint8_t* psk,
                                size_t psk_len) = 0;
    virtual bool sendTeamChat(const ::team::proto::TeamChatMessage& message,
                              uint8_t team_channel_raw) = 0;
};

} // namespace ui::presentation_sources
