#pragma once

#include <iostream>

// The pipe substitutes for USB. Requests go through the production
// envelope, shared chat owner and page encoders with one reusable arena.
namespace
{
void seedDirectory()
{
    auto& peer = fake_app::messaging.contacts.example;
    peer.valid = true;
    peer.identity = chat::makeMeshPeerNodeIdentity(chat::MeshProtocol::Meshtastic, 71);
    std::strcpy(peer.display_name, "Trail station");

    auto& row = fake_app::service.message;
    row.from = row.peer = 71;
    row.channel = chat::ChannelId::PRIMARY;
    row.protocol = chat::MeshProtocol::Meshtastic;
    row.msg_id = 808;
    row.status = chat::MessageStatus::Incoming;
    row.timestamp = 1700000000;
    row.store_sequence = (UINT64_C(1) << 56) + 7;
    row.text = std::string(299, 'a') + "\xe5\xb1\xb1" + " trail";
    auto& thread = fake_app::service.thread;
    thread.id = chat::conversationIdForMessage(row);
    thread.last_timestamp = row.timestamp;
    thread.unread = thread.message_count = 1;
    thread.latest_sequence = row.store_sequence;

    auto& team = team_store.value;
    team.has_team_id = team.has_team_psk = team.in_team = true;
    team.team_id.fill(9);
    team.security_round = 3;
    // Two real-layout CH3 rows span the 300-byte management boundary.
    for (uint8_t id : {1, 2})
    {
        const auto at = log_store.history.size();
        log_store.history.resize(at + 28);
        auto* h = log_store.history.data() + at;
        h[0] = 'C';
        h[1] = 'H';
        h[2] = 3;
        h[3] = 1;
        h[4] = 10;
        h[8] = 71;
        h[12] = 1;
        h[13] = id;
        h[16] = 130;
        h[19] = 1;
        h[20] = 2;
        h[24] = 40 + id;
        log_store.history.insert(log_store.history.end(), 130, 'a' + id);
    }
}

int queryLoopback()
{
    seedDirectory();
    std::string hex;
    while (std::getline(std::cin, hex))
    {
        assert(hex.size() <= 2 * sizeof(output) && !(hex.size() % 2));
        for (size_t i = 0; i < hex.size(); i += 2)
            output[i / 2] = static_cast<uint8_t>(std::stoul(hex.substr(i, 2), nullptr, 16));
        management::EnvelopeView request;
        assert(management::decodeEnvelope(output, hex.size() / 2, request));
        std::memcpy(session, request.session, sizeof(session));
        std::memcpy(request_id, request.request, sizeof(request_id));
        uint8_t* result = output + 41;
        const size_t capacity = sizeof(output) - 41;
        size_t written = 0;
        Status status = Status::Ok;
        if (request.code == uint16_t(Operation::Capabilities))
        {
            CmpWriter caps(result, capacity);
            const auto count = chat_runtime::operationCount();
            assert(caps.array(6) && caps.unsignedInteger(1) && caps.unsignedInteger(sizeof(output)) &&
                   caps.unsignedInteger(320) && caps.unsignedInteger(1) && caps.array(count + 1) && caps.unsignedInteger(0));
            for (size_t i = 0; i < count; ++i)
                assert(caps.unsignedInteger(uint16_t(chat_runtime::kOperations[i])));
            assert(caps.unsignedInteger(7));
            written = caps.size();
        }
        else
        {
            bool deferred = false;
            status = chat_runtime::process(request, 1, result, capacity, written, deferred);
            assert(!deferred);
            if (status != Status::Ok)
            {
                *result = 0xc0;
                written = 1;
            }
        }
        size_t length = 0;
        assert(management::encodeEnvelope(session, request_id, uint16_t(status), result, written,
                                          output, sizeof(output), length));
        constexpr char digits[] = "0123456789abcdef";
        for (size_t i = 0; i < length; ++i) std::cout << digits[output[i] >> 4] << digits[output[i] & 15];
        std::cout << std::endl;
    }
    assert(fake_app::service.thread.unread == 1 && !fake_app::service.sends && !team_sends && !log_store.appends);
    if (chat_runtime::runtime) reboot();
    return 0;
}
} // namespace
