#pragma once

#include "hostlink/management_envelope.h"
#include "platform/ui/team_ui_chat_log_store.h"
#include "platform/ui/team_ui_snapshot_store.h"
#include <cstring>

namespace team::ui
{
inline bool teamHistorySupported()
{
    return team_ui_chat_log_store().supportsHistoryChunks();
}

// Adapt the Team port to the existing byte-oriented management envelope.
// Only the history provider knows about media, files and native records.
inline hostlink::management::Status readTeamHistoryChunk(const TeamId& id, uint32_t round, uint32_t offset,
                                                         uint32_t& total, uint32_t& media,
                                                         uint8_t* buffer, size_t capacity, size_t& count)
{
    using hostlink::management::Status;
    count = 0;
    auto& log = team_ui_chat_log_store();
    if (!log.supportsHistoryChunks()) return Status::Unsupported;
    TeamChatAccess access;
    if (!team_ui_snapshot_store().chatAccess(access)) return Status::Unauthorized;
    if (access.team_id != id || access.security_round != round) return Status::StaleIdentity;
    size_t written = 0;
    const auto limit = capacity > 300 ? 300 : capacity;
    if (!buffer || !limit || (!offset && (total || media)) || offset > total) return Status::InvalidField;
    uint32_t length = total, token = media;
    auto status = log.readHistoryChunk(id, round, offset, length, token, buffer, limit, written);
    if (status == TeamHistoryStatus::Ok)
    {
        if (length > 262144 || written > limit || offset > length || written > length - offset ||
            (length && (!written || !token)) || (offset && (length != total || token != media)))
            status = TeamHistoryStatus::Conflict;
        else if (!team_ui_snapshot_store().chatAccess(access) || access.team_id != id || access.security_round != round)
            status = TeamHistoryStatus::StaleIdentity;
    }
    if (status != TeamHistoryStatus::Ok) std::memset(buffer, 0, limit);
    switch (status)
    {
    case TeamHistoryStatus::Ok:
        total = length;
        media = token;
        count = written;
        return Status::Ok;
    case TeamHistoryStatus::Unsupported:
        return Status::Unsupported;
    case TeamHistoryStatus::Unauthorized:
        return Status::Unauthorized;
    case TeamHistoryStatus::InvalidField:
        return Status::InvalidField;
    case TeamHistoryStatus::Conflict:
        return Status::Conflict;
    case TeamHistoryStatus::Busy:
        return Status::Busy;
    case TeamHistoryStatus::StorageUnavailable:
        return Status::StorageUnavailable;
    case TeamHistoryStatus::LimitExceeded:
        return Status::LimitExceeded;
    case TeamHistoryStatus::StaleIdentity:
        return Status::StaleIdentity;
    }
    return Status::Unsupported;
}
} // namespace team::ui
