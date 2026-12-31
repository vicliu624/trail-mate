#include "../../platform/esp/arduino_common/src/hostlink/hostlink_chat_runtime.cpp"
#include "platform/esp/arduino_common/hostlink/hostlink_text.h"
#include <cassert>
using namespace hostlink;
using namespace hostlink::chat_management;
using management::Operation;
using management::Status;
namespace
{
struct SnapshotStore final : team::ui::ITeamUiSnapshotStore
{
    team::ui::TeamUiSnapshot value;
    bool chatAccess(team::ui::TeamChatAccess& out) const override
    {
        return team::ui::projectTeamChatAccess(value, out);
    }
    bool load(team::ui::TeamUiSnapshot& out) override
    {
        out = value;
        return true;
    }
    void save(const team::ui::TeamUiSnapshot& in) override { value = in; }
    void clear() override { value = {}; }
} team_store;
struct LogStore final : team::ui::ITeamUiChatLogStore
{
    unsigned appends = 0;
    bool saved = true;
    bool readable = true;
    std::vector<uint8_t> history;
    bool change_round = false;
    bool supportsHistoryChunks() const override { return readable; }
    team::ui::TeamHistoryStatus readHistoryChunk(const team::TeamId& id, uint32_t round, uint32_t offset,
                                                 uint32_t& total, uint32_t& media,
                                                 uint8_t* buffer, size_t capacity, size_t& count) const override
    {
        assert(id == team_store.value.team_id && round == team_store.value.security_round);
        if (!history.empty())
        {
            if (offset && (media != 7 || total != history.size())) return team::ui::TeamHistoryStatus::Conflict;
            if (offset >= history.size()) return team::ui::TeamHistoryStatus::InvalidField;
            count = std::min(history.size() - offset, capacity);
            total = history.size();
            media = 7;
            std::memcpy(buffer, history.data() + offset, count);
            return team::ui::TeamHistoryStatus::Ok;
        }
        assert(offset == 0 && total == 0 && media == 0 && capacity == 300);
        if (change_round) ++team_store.value.security_round;
        std::memcpy(buffer, "CH", 2);
        count = total = 2;
        media = 7;
        return team::ui::TeamHistoryStatus::Ok;
    }
    bool appendText(const team::TeamId&, uint32_t, bool, uint32_t, const std::string&) override { return false; }
    bool appendStructured(const team::TeamId&, uint32_t, bool, uint32_t, team::proto::TeamChatType, const std::vector<uint8_t>&) override
    {
        ++appends;
        return saved;
    }
    bool loadRecent(const team::TeamId&, size_t, std::vector<team::ui::TeamChatLogEntry>&) override { return true; }
} log_store;
unsigned team_sends = 0;
uint32_t team_message_id = 0;
} // namespace
namespace team::ui
{
ITeamUiSnapshotStore& team_ui_snapshot_store() { return team_store; }
ITeamUiChatLogStore& team_ui_chat_log_store() { return log_store; }
} // namespace team::ui
namespace ui::team_actions
{
TeamControllerChatCommandPort::TeamControllerChatCommandPort(team::TeamController& controller) : controller_(controller) {}
bool TeamControllerChatCommandPort::setKeysFromPsk(const team::TeamId&, uint32_t, const uint8_t*, size_t) { return true; }
bool TeamControllerChatCommandPort::sendTeamChat(const team::proto::TeamChatMessage& message, uint8_t channel)
{
    assert(channel == 2);
    ++team_sends;
    team_message_id = message.header.msg_id;
    return true;
}
} // namespace ui::team_actions
namespace sys
{
uint32_t epoch_seconds_now() { return 1800000000; }
uint32_t millis_now() { return 1000; }
} // namespace sys
uint8_t session[16] = {7}, request_id[16] = {8};
uint8_t output[512];
std::vector<uint8_t> body;
Status command(Operation operation, bool& deferred)
{
    management::EnvelopeView request{session, request_id, uint16_t(operation), body.data(), body.size()};
    size_t size;
    return chat_runtime::process(request, 99, output, sizeof(output), size, deferred);
}
void prepare(uint8_t op, const char* text)
{
    auto* state = chat_runtime::get();
    uint8_t op_id[16] = {op};
    CmpWriter writer(output, sizeof(output));
    assert(writer.array(4) && writer.array(2) && writer.binary({state->store, 16}) && writer.binary({state->current_context, 16}) &&
           writer.binary({op_id, 16}) && writer.array(4) && writer.unsignedInteger(1) && writer.unsignedInteger(0) &&
           writer.unsignedInteger(0) && writer.binary({nullptr, 0}) && writer.text(text));
    body.assign(output, output + writer.size());
}
void pump(bool connected)
{
    for (unsigned i = 0; i < 30 && chat_runtime::busy(); ++i) chat_runtime::advance(output, sizeof(output), connected);
    assert(!chat_runtime::busy());
}
void reboot()
{
    auto*& state = chat_runtime::runtime;
    nvs_close(state->nvs);
    state->~Runtime();
    std::free(state);
    state = nullptr;
}
#include "query_loopback.h"

int main(int argc, char** argv)
{
    if (argc == 2 && !std::strcmp(argv[1], "--query-loopback")) return queryLoopback();
    bool deferred = false;
    body = {0x90};
    assert(command(Operation::ChatCapabilities, deferred) == Status::Ok && !deferred);
    auto prepare_target = [&](uint8_t op, uint8_t protocol, uint8_t channel, uint8_t kind, ByteView address)
    {
        auto* current = chat_runtime::get();
        uint8_t op_id[16] = {op};
        CmpWriter request(output, sizeof(output));
        assert(request.array(4) && request.array(2) && request.binary({current->store, 16}) &&
               request.binary({current->current_context, 16}) && request.binary({op_id, 16}) &&
               request.array(4) && request.unsignedInteger(protocol) && request.unsignedInteger(channel) &&
               request.unsignedInteger(kind) && request.binary(address) && request.text("v1 target"));
        body.assign(output, output + request.size());
    };
    const uint8_t broadcast_id[] = {255, 255, 255, 255};
    prepare_target(9, 1, 0, 1, {broadcast_id, sizeof(broadcast_id)});
    assert(command(Operation::ChatSend, deferred) == Status::Unsupported && !deferred);
    prepare_target(9, 5, 0, 0, {});
    assert(command(Operation::ChatSend, deferred) == Status::Unsupported && !deferred);
    fake_app::config.value.mesh_protocol = static_cast<chat::MeshProtocol>(5);
    body = {0x90};
    assert(command(Operation::ChatCapabilities, deferred) == Status::Unsupported);
    fake_app::config.value.mesh_protocol = chat::MeshProtocol::Meshtastic;
    assert(command(Operation::ChatCapabilities, deferred) == Status::Ok && fake_app::service.sends == 0);
    assert(chat_runtime::operationCount() == 7 && chat_runtime::handles(118) && !chat_runtime::handles(119));
    log_store.readable = false;
    assert(chat_runtime::operationCount() == 6);
    assert(command(Operation::TeamHistory, deferred) == Status::Unsupported);
    log_store.readable = true;
    assert(command(Operation::TeamHistory, deferred) == Status::Unauthorized);
    assert(command(static_cast<Operation>(119), deferred) == Status::Unsupported && !deferred);
    {
        const auto* active = chat_runtime::get();
        CmpWriter writer(output, sizeof(output));
        assert(writer.array(3) && writer.binary({active->store, 16}) &&
               writer.binary({active->current_context, 16}) && writer.unsignedInteger(0));
        body.assign(output, output + writer.size());
        platform::esp::arduino_common::storage::external_owner = true;
        assert(command(Operation::ChatPeers, deferred) == Status::Busy);
        platform::esp::arduino_common::storage::external_owner = false;
        assert(command(Operation::ChatPeers, deferred) == Status::Ok && !deferred);
        assert(command(Operation::ChatConversations, deferred) == Status::Ok && !deferred);
        assert(output[0] == 0x93 && output[1] == 0 && output[2] == 0 && output[3] == 0xc0);
        fake_app::service.active = chat::MeshProtocol::MeshCore;
        assert(command(Operation::ChatConversations, deferred) == Status::StaleIdentity);
        fake_app::service.active = chat::MeshProtocol::Meshtastic;
        fake_app::messaging.contacts.active = chat::MeshProtocol::MeshCore;
        assert(command(Operation::ChatPeers, deferred) == Status::StaleIdentity);
        fake_app::messaging.contacts.active = chat::MeshProtocol::Meshtastic;
        fake_app::service.on_read = []
        { ++fake_app::config.value.meshtastic_config.tx_power; };
        assert(command(Operation::ChatConversations, deferred) == Status::StaleIdentity);
        fake_app::service.on_read = {};
        --fake_app::config.value.meshtastic_config.tx_power;
        fake_app::service.persistent = false;
        assert(command(Operation::ChatPeers, deferred) == Status::StaleIdentity);
        fake_app::service.persistent = true;
        ++platform::esp::arduino_common::storage::media_session;
        assert(command(Operation::ChatPeers, deferred) == Status::StaleIdentity);
        --platform::esp::arduino_common::storage::media_session;
        assert(command(Operation::ChatPeers, deferred) == Status::Ok);
        body[3] ^= 1;
        assert(command(Operation::ChatPeers, deferred) == Status::StaleIdentity);
        assert(fake_app::service.sends == 0);
    }
    fake_app::service.before_send = []
    {
        assert(fake_nvs::durable.count("s0"));
        SubmissionRecord record;
        const auto& blob = fake_nvs::durable.at("s0");
        assert(decodeRecord({blob.data(), blob.size()}, record));
        assert(record.state == SubmissionState::Reserved);
    };
    prepare(1, "hello");
    platform::esp::arduino_common::storage::external_owner = true;
    assert(command(Operation::ChatSend, deferred) == Status::Busy);
    assert(fake_app::service.sends == 0);
    platform::esp::arduino_common::storage::external_owner = false;
    assert(command(Operation::ChatSend, deferred) == Status::Ok && deferred);
    assert(command(Operation::ChatHistory, deferred) == Status::Busy && !deferred);
    std::fill(body.begin(), body.end(), 0xff); // Request arena may be reused immediately.
    pump(false);                               // Disconnect does not cancel or repeat accepted work.
    assert(fake_app::service.sends == 1 && fake_app::service.message.text == "hello");
    assert(fake_usb::replies.empty());
    prepare(1, "hello");
    assert(command(Operation::ChatSend, deferred) == Status::Ok && deferred);
    pump(true);
    assert(fake_app::service.sends == 1 && fake_usb::sequence == 99);
    prepare(1, "different");
    assert(command(Operation::ChatSend, deferred) == Status::Ok);
    pump(true);
    management::EnvelopeView response;
    assert(management::decodeEnvelope(fake_usb::replies.back().data(), fake_usb::replies.back().size(), response));
    assert(response.code == uint16_t(Status::Conflict) && fake_app::service.sends == 1);
    reboot();
    body = {0x90};
    assert(command(Operation::ChatCapabilities, deferred) == Status::Ok);
    prepare(1, "hello");
    assert(command(Operation::ChatSend, deferred) == Status::Ok);
    pump(true);
    assert(fake_app::service.sends == 1); // Durable duplicate survives reboot.
    prepare(2, "no persistence");
    fake_nvs::fail_commit = true;
    assert(command(Operation::ChatSend, deferred) == Status::Ok);
    pump(true);
    assert(fake_app::service.sends == 1);
    fake_nvs::fail_commit = false;
    fake_nvs::pending.clear();
    prepare(3, "changed context");
    assert(command(Operation::ChatSend, deferred) == Status::Ok);
    fake_app::config.value.mesh_protocol = chat::MeshProtocol::MeshCore;
    pump(true);
    assert(fake_app::service.sends == 1);
    fake_app::config.value.mesh_protocol = chat::MeshProtocol::Meshtastic;
    team_store.value.in_team = true;
    team_store.value.has_team_id = true;
    team_store.value.has_team_psk = true;
    team_store.value.team_id.fill(9);
    team_store.value.security_round = 3;
    body = {0x90};
    assert(command(Operation::ChatCapabilities, deferred) == Status::Ok);
    auto* state = chat_runtime::get();
    {
        CmpWriter page(output, sizeof(output));
        assert(page.array(7) && page.binary({state->store, 16}) && page.binary({state->current_context, 16}) &&
               page.binary({team_store.value.team_id.data(), 8}) && page.unsignedInteger(team_store.value.security_round) &&
               page.unsignedInteger(0) && page.unsignedInteger(0) && page.unsignedInteger(0));
        body.assign(output, output + page.size());
        assert(command(Operation::TeamHistory, deferred) == Status::Ok && !deferred);
        assert(output[0] == 0x96 && output[13] == 2 && output[14] == 7 && output[17] == 'C' && output[18] == 'H');
        // Test the real management buffer layout with overlapping input and output.
        std::memcpy(output, body.data(), body.size());
        management::EnvelopeView packet{session, request_id, uint16_t(Operation::TeamHistory), output, body.size()};
        size_t written = 0;
        assert(chat_runtime::process(packet, 99, output, sizeof(output), written, deferred) == Status::Ok);
        assert(written == 19 && output[17] == 'C' && output[18] == 'H');
        packet.body = body.data();
        assert(chat_runtime::process(packet, 99, output, 5, written, deferred) == Status::LimitExceeded && written == 0);
        team_store.value.kicked_out = true;
        assert(command(Operation::TeamHistory, deferred) == Status::Unauthorized);
        team_store.value.kicked_out = false;
        log_store.change_round = true;
        assert(command(Operation::TeamHistory, deferred) == Status::StaleIdentity);
        log_store.change_round = false;
        assert(command(Operation::TeamHistory, deferred) == Status::StaleIdentity);
        --team_store.value.security_round;
        assert(command(Operation::TeamHistory, deferred) == Status::Ok);
        body[39] ^= 1;
        assert(command(Operation::TeamHistory, deferred) == Status::StaleIdentity);
    }
    uint8_t operation[16] = {4};
    CmpWriter writer(output, sizeof(output));
    assert(writer.array(4) && writer.array(2) && writer.binary({state->store, 16}) && writer.binary({state->current_context, 16}) &&
           writer.binary({operation, 16}) && writer.array(4) && writer.unsignedInteger(1) && writer.unsignedInteger(2) &&
           writer.unsignedInteger(2) && writer.binary({team_store.value.team_id.data(), 8}) && writer.text("Team common path"));
    body.assign(output, output + writer.size());
    log_store.saved = false;
    assert(command(Operation::ChatSend, deferred) == Status::Ok);
    pump(true);
    assert(team_sends == 1 && team_message_id != 0 && log_store.appends == 1);
    bool found = false;
    for (const auto& item : fake_nvs::durable)
    {
        SubmissionRecord record;
        if (decodeRecord({item.second.data(), item.second.size()}, record) && record.operation[0] == 4)
        {
            found = true;
            assert(record.state == SubmissionState::Submitted);
            assert(record.failure == (0x4000U | uint16_t(ui::UiActionFailure::StorageError)));
            uint32_t recorded_id = 0;
            for (unsigned i = 0; i < 4; ++i) recorded_id |= uint32_t(record.message[i]) << (i * 8);
            assert(recorded_id == team_message_id);
        }
    }
    assert(found);
    assert(command(Operation::ChatSend, deferred) == Status::Ok);
    pump(true);
    assert(team_sends == 1 && log_store.appends == 1); // Partial success must not resend.
    fake_app::service.before_send = {};
    fake_app::config.value.mesh_protocol = chat::MeshProtocol::MeshCore;
    auto& seventh = fake_app::config.value.meshcore_config.meshCoreChannel(7);
    seventh.enabled = true;
    seventh.key[0] = 1;
    body = {0x90};
    assert(command(Operation::ChatCapabilities, deferred) == Status::Ok);
    prepare_target(5, 2, 7, 0, {});
    assert(command(Operation::ChatSend, deferred) == Status::Ok && deferred);
    pump(true);
    assert(fake_app::service.sends == 2 && uint8_t(fake_app::service.message.channel) == 7);
    bool checked = false;
    for (const auto& item : fake_nvs::durable)
    {
        SubmissionRecord record;
        if (!decodeRecord({item.second.data(), item.second.size()}, record) || record.operation[0] != 5) continue;
        chat_runtime::refreshDelivery(record);
        assert(record.delivery_state != 0);
        fake_app::service.message.peer = 42;
        chat_runtime::refreshDelivery(record);
        assert(record.delivery_state == 0);
        checked = true;
    }
    assert(checked);
    seventh.enabled = false;
    body = {0x90};
    assert(command(Operation::ChatCapabilities, deferred) == Status::Ok);
    prepare_target(7, 2, 7, 0, {});
    assert(command(Operation::ChatSend, deferred) == Status::Ok && deferred);
    pump(true);
    assert(fake_app::service.sends == 2);
    fake_app::config.value.mesh_protocol = chat::MeshProtocol::Reticulum;
    body = {0x90};
    assert(command(Operation::ChatCapabilities, deferred) == Status::Ok);
    prepare_target(6, 4, 0, 0, {});
    assert(command(Operation::ChatSend, deferred) == Status::Unsupported && !deferred);
    const uint8_t hash[16] = {9};
    prepare_target(6, 4, 0, 1, {hash, sizeof(hash)});
    assert(command(Operation::ChatSend, deferred) == Status::Ok && deferred);
    pump(true);
    assert(fake_app::service.sends == 3 && chat::sameReticulumDestinationHash(fake_app::service.message.reticulum_identity, hash));
    fake_app::messaging.contacts.ignored = true;
    prepare_target(8, 4, 0, 1, {hash, sizeof(hash)});
    assert(command(Operation::ChatSend, deferred) == Status::Ok && deferred);
    pump(true);
    assert(fake_app::service.sends == 3);
    reboot();

    static_assert(sizeof(PendingCommand) == 528);
    auto& config = fake_app::config.value;
    auto& contacts = fake_app::messaging.contacts;
    contacts.ignored = false;
    config.mesh_protocol = chat::MeshProtocol::Meshtastic;
    PendingCommand queued{};
    queued.to = UINT32_MAX;
    queued.payload_len = kMaxFrameLen - 8;
    std::memset(queued.payload, 'v', queued.payload_len);
    const auto execute = [&]()
    { return hostlink::text::execute(queued, fake_app::messaging, config); };
    assert(hostlink::text::capture(queued, config.mesh_protocol, contacts));
    assert(execute() == ErrorCode::Ok && !fake_app::service.message.peer);
    assert(fake_app::service.message.text == std::string(queued.payload_len, 'v'));
    config.mesh_protocol = chat::MeshProtocol::MeshCore;
    assert(execute() == ErrorCode::InvalidParam);
    queued.to = 77;
    contacts.row.protocol = chat::contacts::NodeProtocolType::MeshCore;
    contacts.row.node_id = queued.to;
    contacts.row.channel = 0;
    contacts.row.meshcore_public_key[0] = 77;
    assert(!hostlink::text::capture(queued, config.mesh_protocol, contacts));
    queued.payload_len = hostlink::text::kPeerOffset;
    assert(hostlink::text::capture(queued, config.mesh_protocol, contacts));
    assert(execute() == ErrorCode::Ok && fake_app::service.message.peer == 77);
    assert(fake_app::service.message.text == std::string(queued.payload_len, 'v'));
    contacts.unique = false;
    assert(execute() != ErrorCode::Ok);
    contacts.unique = true;
    contacts.row.meshcore_public_key.back() = 8;
    assert(execute() != ErrorCode::Ok && fake_app::service.sends == 5);
}
