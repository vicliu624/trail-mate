#include "hostlink/chat_sync.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <vector>

using namespace hostlink;
using namespace hostlink::chat_management;
using management::Status;

namespace
{
constexpr uint64_t kSequence = (UINT64_C(1) << 56) + 7;
struct Messaging
{
    chat::MeshProtocol owner = chat::MeshProtocol::Meshtastic;
    chat::MeshPeerRecord peer;
    chat::read::StoredConversation thread;
    chat::ChatMessage message;
    bool ready = true;
    bool change_owner = false;
    bool change_tail = false;
    bool fail_catalog = false;
    chat::MeshPeerDirectoryStatus directory_status{};
    size_t available = 1;
    size_t visits = 0;
    bool busy_after_visit = false;
    Messaging& getChatService() { return *this; }
    Messaging& getContactService() { return *this; }
    chat::MeshProtocol getActiveProtocol() const { return owner; }
    bool isDataReady() const { return ready; }
    chat::MeshPeerDirectoryStatus visitCurrentPeers(chat::IMeshPeerDirectoryVisitor& visitor)
    {
        visits = 0;
        while (directory_status.succeeded() && visits < available)
        {
            ++visits;
            if (!visitor.visit(peer)) break;
        }
        if (busy_after_visit) return chat::MeshPeerDirectoryStatus::fail(chat::MeshPeerDirectoryStatusCode::Busy);
        return directory_status;
    }
    bool readStoredConversation(chat::MeshProtocol protocol, size_t index,
                                chat::read::StoredConversation& row, size_t& total) const
    {
        if (owner != protocol || fail_catalog) return false;
        total = 1;
        if (!index) row = thread;
        return true;
    }
    std::vector<chat::ChatMessage> readStoredMessage(const chat::ConversationId& id, size_t offset, size_t& total)
    {
        assert(id == thread.id);
        total = thread.message_count;
        if (change_owner) owner = chat::MeshProtocol::MeshCore;
        if (change_tail) ++thread.latest_sequence;
        if (offset >= total) return {};
        return {message};
    }
};

struct Cursor
{
    uint64_t index = 0, offset = 0, part = 0, channel = 0, peer = 42, stamp = 10, sequence = kSequence;
    ByteView destination{};
    bool stale = false;
    bool old_request = false;
};
Messaging app;
std::array<uint8_t, 512> arena;
uint8_t store[16] = {1}, context[16] = {2};
size_t size = 0;

Status query(unsigned code, const Cursor& q = {}, size_t capacity = 471)
{
    arena.fill(0);
    auto* data = arena.data() + 39;
    CmpWriter writer(data, arena.size() - 39);
    assert(writer.array(code == 117 ? (q.old_request ? 9 : 10) : 3) && writer.binary({store, 16}) &&
           writer.binary({q.stale ? store : context, 16}) && writer.unsignedInteger(q.index));
    if (code == 117)
    {
        assert(writer.unsignedInteger(q.channel) && writer.unsignedInteger(q.peer) && writer.binary(q.destination) &&
               writer.unsignedInteger(q.stamp) && writer.unsignedInteger(q.offset) && writer.unsignedInteger(q.part));
        if (!q.old_request) assert(writer.unsignedInteger(q.sequence));
    }
    management::EnvelopeView request{store, context, uint16_t(code), data, writer.size()};
    size = 99;
    const auto status = chat_sync::read(app, request, store, context, app.owner, arena.data() + 41, capacity, size);
    assert(status == Status::Ok ? (size && size <= capacity) : size == 0);
    return status;
}

void emit()
{
    for (size_t i = 0; i < size; ++i) std::printf("%02x", unsigned(arena[41 + i]));
    std::puts("");
}

void number(CmpReader& reader, uint64_t expected)
{
    uint64_t value = 0;
    assert(reader.unsignedInteger(value) && value == expected);
}

void header(CmpReader& reader, size_t expected)
{
    size_t count = 0;
    assert(reader.array(count, expected) && count == expected);
}

void address(CmpReader& reader, ByteView expected)
{
    ByteView actual{};
    assert(reader.binary(actual, 32) && actual.size == expected.size);
    assert(!actual.size || std::memcmp(actual.data, expected.data, actual.size) == 0);
}

void verifyPeer(ByteView expected)
{
    CmpReader reader({arena.data() + 41, size});
    header(reader, 2);
    number(reader, 0);
    header(reader, 13);
    number(reader, chat::meshPeerProjectedNodeId(app.peer));
    address(reader, expected);
    std::string_view name;
    assert(reader.text(name, 64) && reader.text(name, 64) && reader.text(name, 64) && name == "Trail");
    number(reader, 1);
    number(reader, 0);
    number(reader, 255);
    number(reader, 255);
    int64_t coordinate = 0;
    assert(reader.signedInteger(coordinate) && coordinate == -337000000);
    assert(reader.signedInteger(coordinate) && coordinate == 1510000000);
    assert(reader.signedInteger(coordinate) && coordinate == -950);
    assert(reader.nil() && reader.finished());
}

void verifyThread(const Cursor& expected)
{
    CmpReader reader({arena.data() + 41, size});
    header(reader, 3);
    number(reader, 0);
    number(reader, 1);
    header(reader, 7);
    number(reader, expected.channel);
    number(reader, expected.peer);
    address(reader, expected.destination);
    std::string_view name;
    assert(reader.text(name, 64) && name == chat::fallbackConversationName(app.thread.id));
    number(reader, expected.stamp);
    number(reader, 2);
    number(reader, expected.sequence);
    assert(reader.finished());
}

void verifyChunk(size_t offset, size_t length)
{
    CmpReader reader({arena.data() + 41, size});
    header(reader, 3);
    number(reader, 0);
    number(reader, 2);
    header(reader, 10);
    number(reader, 42);
    number(reader, 123);
    number(reader, 10);
    number(reader, 0);
    assert(reader.nil() && reader.nil());
    number(reader, app.message.text.size());
    number(reader, offset);
    ByteView payload{};
    assert(reader.binary(payload, 300) && payload.size == length);
    assert(!std::memcmp(payload.data, app.message.text.data() + offset, length));
    assert(reader.nil() && reader.finished());
}

void boundaries()
{
    Cursor q;
    q.stale = true;
    assert(query(117, q) == Status::StaleIdentity);
    q = {};
    q.old_request = true;
    assert(query(117, q) == Status::InvalidField);
    q = {};
    q.sequence = 0;
    assert(query(117, q) == Status::InvalidField);
    q.sequence = UINT64_MAX;
    assert(query(117, q) == Status::Conflict);
    q = {};
    ++q.stamp;
    assert(query(117, q) == Status::Conflict);
    q = {};
    q.index = UINT64_MAX;
    assert(query(115, q) == Status::InvalidField);
    q.index = 2;
    assert(query(115, q) == Status::Conflict && query(116, q) == Status::Conflict);
    q.index = 1;
    assert(query(117, q) == Status::Conflict);
    q = {};
    q.offset = 2;
    assert(query(117, q) == Status::Ok && arena[41 + size - 1] == 0xc0);
    q.part = 1;
    assert(query(117, q) == Status::Conflict);
    q.offset = 3;
    assert(query(117, q) == Status::Conflict);
    q.offset = UINT64_MAX;
    assert(query(117, q) == Status::InvalidField);
    q = {};
    q.part = app.message.text.size();
    assert(query(117, q) == Status::Conflict);
    q.part = 65536;
    assert(query(117, q) == Status::InvalidField);
    for (auto code : {115U, 116U, 117U}) assert(query(code, {}, 4) == Status::LimitExceeded);
    assert(query(118) == Status::Unsupported);
    app.ready = false;
    assert(query(116) == Status::Busy);
    app.ready = true;
    app.fail_catalog = true;
    assert(query(117) == Status::Busy);
    app.fail_catalog = false;
    app.directory_status.code = chat::MeshPeerDirectoryStatusCode::Busy;
    assert(query(115) == Status::Busy);
    app.directory_status.code = chat::MeshPeerDirectoryStatusCode::IoError;
    assert(query(115) == Status::StorageUnavailable);
    app.directory_status = {};
}

void slowDirectoryAndLongRows()
{
    app.available = 1024;
    assert(query(115, {4}) == Status::Ok && app.visits == 5);
    assert(query(115, {1023}) == Status::Ok && app.visits == 1024);
    assert(query(115, {1024}) == Status::Ok && app.visits == 1024 && arena[41 + size - 1] == 0xc0);
    assert(query(115, {UINT32_MAX}) == Status::Conflict && app.visits == 1024);
    app.available = 1;
    app.busy_after_visit = true;
    assert(query(115) == Status::Busy && !size);
    app.busy_after_visit = false;
    auto original = app.message.text;
    app.message.text.assign(UINT16_MAX, 'y');
    assert(query(117, {0, 0, UINT16_MAX - 1}) == Status::Ok);
    verifyChunk(UINT16_MAX - 1, 1);
    app.message.text.push_back('x');
    assert(query(117) == Status::LimitExceeded);
    app.message.text = original;
}

void changedScope()
{
    Cursor q;
    q.part = 300;
    app.change_tail = true;
    assert(query(117, q) == Status::Conflict);
    app.change_tail = false;
    assert(query(117, q) == Status::Conflict);
    app.thread.latest_sequence = kSequence;
    app.change_owner = true;
    assert(query(117, q) == Status::StaleIdentity);
    app.change_owner = false;
    app.owner = chat::MeshProtocol::Meshtastic;
    ++app.message.peer;
    assert(query(117, q) == Status::Conflict);
    --app.message.peer;
    app.message.protocol = chat::MeshProtocol::MeshCore;
    assert(query(117, q) == Status::Conflict);
    app.message.protocol = app.owner;
    app.owner = static_cast<chat::MeshProtocol>(5);
    assert(query(115) == Status::Unsupported && query(116) == Status::Unsupported);
}

void otherOwners()
{
    Cursor q;
    app.owner = app.thread.id.protocol = app.message.protocol = chat::MeshProtocol::MeshCore;
    app.thread.id.channel = app.message.channel = static_cast<chat::ChannelId>(7);
    q.channel = 7;
    app.peer.identity.protocol = app.owner;
    assert(query(115) == Status::Ok && arena[41 + size - 1] == 0xc0);
    uint8_t key[32] = {42};
    assert(chat::makeMeshPeerPublicKeyIdentity(app.owner, key, sizeof(key), app.peer.identity));
    app.peer.meshcore.node_id_hint = 42;
    assert(query(115) == Status::Ok);
    verifyPeer({key, sizeof(key)});
    assert(query(116) == Status::Ok);
    verifyThread(q);
    assert(query(117, q) == Status::Ok);
    q.channel = 0;
    assert(query(117, q) == Status::Conflict);
    app.owner = app.thread.id.protocol = app.message.protocol = chat::MeshProtocol::Reticulum;
    app.thread.id.channel = app.message.channel = chat::ChannelId::PRIMARY;
    assert(query(116) == Status::Conflict);
    uint8_t hash[chat::kReticulumPeerHashSize] = {};
    app.thread.id.reticulum_identity = chat::makeReticulumDestinationIdentity(hash);
    assert(query(116) == Status::Conflict);
    hash[15] = 42;
    app.message.reticulum_identity = app.thread.id.reticulum_identity = chat::makeReticulumDestinationIdentity(hash);
    app.peer.identity = chat::makeMeshPeerReticulumIdentity(app.message.reticulum_identity);
    q.peer = 0;
    q.destination = {hash, sizeof(hash)};
    assert(query(115) == Status::Ok);
    verifyPeer(q.destination);
    assert(query(116) == Status::Ok);
    verifyThread(q);
    assert(query(117, q) == Status::Ok);
    hash[0] = 1;
    assert(query(117, q) == Status::Conflict);
    hash[0] = 0;
    app.message.reticulum_identity.destination_hash[0] = 1;
    assert(query(117, q) == Status::Conflict);
    app.message.reticulum_identity = app.thread.id.reticulum_identity;
    q.destination = {};
    assert(query(117, q) == Status::Conflict);
}
} // namespace

int main()
{
    app.peer.valid = true;
    app.peer.identity.kind = chat::MeshPeerIdentityKind::NodeId;
    app.peer.identity.node_id = 42;
    app.peer.observations.has_position = true;
    app.peer.observations.position.valid = true;
    app.peer.observations.position.latitude_i = -337000000;
    app.peer.observations.position.longitude_i = 1510000000;
    app.peer.observations.has_rssi = true;
    app.peer.observations.rssi = -95;
    std::memcpy(app.peer.user_alias, "Trail", 6);
    app.thread.id.peer = 42;
    app.thread.last_timestamp = 10;
    app.thread.unread = 2;
    app.thread.message_count = 2;
    app.thread.latest_sequence = kSequence;
    app.message.store_sequence = kSequence;
    app.message.from = app.message.peer = 42;
    app.message.msg_id = 123;
    app.message.timestamp = 10;
    app.message.text = std::string(299, 'x') + "\xe5\xb1\xb1";
    assert(query(115) == Status::Ok);
    verifyPeer({});
    emit();
    assert(query(115, {1}) == Status::Ok);
    emit();
    assert(query(116) == Status::Ok);
    verifyThread({});
    emit();
    assert(query(116, {1}) == Status::Ok);
    emit();
    assert(query(117) == Status::Ok);
    verifyChunk(0, 300);
    emit();
    assert(query(117, {0, 0, 300}) == Status::Ok);
    verifyChunk(300, 2);
    emit();
    boundaries();
    slowDirectoryAndLongRows();
    changedScope();
    otherOwners();
    assert(app.thread.unread == 2);
}
