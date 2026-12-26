#include "platform/linux/aprs_file_store.h"
#include "platform/linux/aprs_runtime.h"
#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <thread>

void testMessagePages(const std::filesystem::path& root)
{
    using namespace platform::linux_runtime;
    using radio_link::Error;
    const auto directory = root / ("message-pages-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    communication::AprsStationId local, peer;
    local.callsign.bytes = {'N', '0', 'T', 'E', 'S', 'T'};
    local.callsign.size = 6;
    peer = local;
    peer.ssid = 1;
    const communication::ConversationKey conversation{{communication::Protocol::Aprs, local}, {communication::Protocol::Aprs, peer}};
    std::array<aprs::LocalMessageId, 3> expected{};
    {
        AprsFileStore store(directory.string());
        assert(store.initialize() == Error::None);
        for (unsigned i = 0; i < 6; ++i)
        {
            aprs::MessageView message;
            message.conversation = conversation;
            if (i % 2) std::get<communication::AprsStationId>(message.conversation.peer.value).ssid = 2;
            message.sender = message.conversation.peer;
            message.state = aprs::MessageState::Incoming;
            message.unread = true;
            message.text.bytes[0] = static_cast<char>('0' + i);
            message.text.size = 1;
            assert(store.append(message) == Error::None);
            if (!(i % 2)) expected[i / 2] = message.local_id;
        }
    }
    LinuxAprsRuntime runtime(directory.string());
    runtime.start();
    aprs::PageResult result;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    do
    {
        assert(runtime.messages(conversation, {0, 0}, nullptr, 0, result) == Error::None);
        if (result.total == 3) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while (std::chrono::steady_clock::now() < deadline);
    assert(result.total == 3 && result.written == 0 && result.has_more);
    aprs::MessageView row;
    for (std::uint32_t i = 0; i < 3; ++i)
    {
        assert(runtime.messages(conversation, {i, 1}, &row, 1, result) == Error::None);
        assert(result.total == 3 && result.written == 1 && row.local_id == expected[i]);
        assert(result.has_more == (i < 2));
    }
    assert(runtime.messages(conversation, {99, 1}, &row, 1, result) == Error::None);
    assert(result.total == 3 && result.written == 0 && !result.has_more);
    assert(runtime.messages(conversation, {0, 1}, nullptr, 1, result) == Error::InvalidInput);
    assert(runtime.messages(conversation, {1, 2}, &row, 1, result) == Error::None);
    assert(result.written == 1 && result.has_more && row.local_id == expected[1]);
    auto conversation_row = std::make_unique<aprs::ConversationView>();
    assert(runtime.conversations({0, 1}, conversation_row.get(), 1, result) == Error::None);
    assert(result.total == 2 && result.written == 1 && result.has_more && conversation_row->latest.local_id == 6 && conversation_row->unread == 3);
    assert(runtime.conversations({1, 1}, conversation_row.get(), 1, result) == Error::None && conversation_row->latest.local_id == 5 && conversation_row->unread == 3);
    const auto revision = result.revision;
    assert(runtime.requestMarkRead(99, conversation).admission == radio_link::Admission::Accepted);
    const auto read_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    do
    {
        assert(runtime.conversations({1, 1}, conversation_row.get(), 1, result) == Error::None);
        if (!conversation_row->unread) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while (std::chrono::steady_clock::now() < read_deadline);
    assert(conversation_row->unread == 0 && result.revision > revision);
    assert(runtime.conversations({0, 1}, conversation_row.get(), 1, result) == Error::None && conversation_row->unread == 3);
    assert(runtime.conversations({UINT32_MAX, 1}, conversation_row.get(), 1, result) == Error::None && !result.written && !result.has_more);
    assert(runtime.conversations({0, 1}, nullptr, 1, result) == Error::InvalidInput);
    runtime.stop();
}
