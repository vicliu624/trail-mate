#pragma once

#include "hostlink/hostlink_service_codec.h"
#include "team/protocol/team_portnum.h"
#include "team/usecase/team_service.h"
#include <cstring>

namespace hostlink::team_scope
{
inline bool teamPort(uint32_t port)
{
    return port == team::proto::TEAM_POSITION_APP || port == team::proto::TEAM_TRACK_APP || port == team::proto::TEAM_WAYPOINT_APP ||
           port == team::proto::TEAM_CHAT_APP || port == team::proto::TEAM_MGMT_APP;
}

// Both USB formats leave room for a generation in the queue tail. Extended
// frames also leave room for their explicit selector. Neither is transmitted.
inline constexpr size_t kGenerationOffset = kMaxFrameLen - sizeof(uint32_t);
inline constexpr size_t kSelectorOffset = kGenerationOffset - sizeof(AppDataTarget);

inline bool capture(PendingCommand& command, const AppDataTarget& target, const team::TeamService* service)
{
    if (!service || !teamPort(command.portnum) || command.payload_len > kGenerationOffset) return false;
    const uint32_t generation = service->positionGeneration();
    if (!generation) return false;
    if (command.payload_len <= kSelectorOffset)
        std::memcpy(command.payload + kSelectorOffset, &target, sizeof(target));
    else
    {
        const AppDataTarget empty{};
        if (target.round || std::memcmp(target.team_id, empty.team_id, sizeof(target.team_id))) return false;
    }
    std::memcpy(command.payload + kGenerationOffset, &generation, sizeof(generation));
    return true;
}

// Only the service owner checks live membership. A legacy frame without a
// team selector is still bound to the generation captured at admission.
inline bool matches(const PendingCommand& command, const team::TeamService* service, bool plain_management = false)
{
    if (!service || !teamPort(command.portnum) || command.payload_len > kGenerationOffset) return false;
    uint32_t generation = 0;
    std::memcpy(&generation, command.payload + kGenerationOffset, sizeof(generation));
    if (!generation || service->positionGeneration() != generation) return false;
    if (!service->hasKeys()) return plain_management && command.portnum == team::proto::TEAM_MGMT_APP;
    AppDataTarget target{};
    if (command.payload_len <= kSelectorOffset)
        std::memcpy(&target, command.payload + kSelectorOffset, sizeof(target));
    team::TeamId id{};
    static_assert(sizeof(target.team_id) == id.size());
    std::memcpy(id.data(), target.team_id, id.size());
    return (id == team::TeamId{} && !target.round) || service->hasKeysFor(id, target.round);
}
} // namespace hostlink::team_scope
