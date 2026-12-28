#pragma once

#include "hostlink/chat_management_codec.h"

namespace hostlink::chat_management
{
// Request bytes can alias the response buffer. Decode and validate all
// borrowed fields before handing any storage back to the writer.
struct TeamHistoryQuery
{
    uint32_t offset = 0;
    uint32_t total = 0;
    uint32_t media = 0;
};

inline management::Status decodeTeamHistory(ByteView body, const uint8_t* store, const uint8_t* context,
                                            ByteView team, uint32_t round, TeamHistoryQuery& out)
{
    using management::Status;
    CmpReader reader(body);
    ByteView requested_store{}, requested_context{}, requested_team{};
    uint64_t requested_round, offset, total, media;
    size_t count;
    if (!reader.array(count, 7) || count != 7 || !id(reader, requested_store) || !id(reader, requested_context) ||
        !reader.binary(requested_team, team.size) || requested_team.size != team.size ||
        !reader.unsignedInteger(requested_round) || requested_round > UINT32_MAX ||
        !reader.unsignedInteger(offset) || !reader.unsignedInteger(total) || !reader.unsignedInteger(media) ||
        offset > total || total > 262144 || media > UINT32_MAX || (!offset && (total || media)) ||
        (offset && !media) || !reader.finished()) return Status::InvalidField;
    if (std::memcmp(requested_store.data, store, kIdSize) || std::memcmp(requested_context.data, context, kIdSize) ||
        std::memcmp(requested_team.data, team.data, team.size) || requested_round != round) return Status::StaleIdentity;
    out = {uint32_t(offset), uint32_t(total), uint32_t(media)};
    return Status::Ok;
}

inline bool writeTeamHistory(CmpWriter& writer, ByteView team, uint32_t round, const TeamHistoryQuery& page,
                             ByteView chunk)
{
    return writer.array(6) && writer.binary(team) && writer.unsignedInteger(round) &&
           writer.unsignedInteger(page.offset) && writer.unsignedInteger(page.total) &&
           writer.unsignedInteger(page.media) && writer.binary(chunk);
}
} // namespace hostlink::chat_management
