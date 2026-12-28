#pragma once

#include "../../../core_communication/include/communication/position.h"
#include "chat/domain/conversation_name.h"
#include "chat/infra/mesh_protocol_traits.h"
#include "chat/ports/i_mesh_peer_directory.h"
#include "chat/read/stored_conversation.h"
#include "hostlink/chat_management_codec.h"
#include "hostlink/management_envelope.h"
#include <algorithm>
#include <cstring>

namespace hostlink::chat_sync
{
using namespace chat_management;
using management::Operation;
using management::Status;

template <size_t N>
inline std::string_view boundedName(const char (&value)[N])
{
    size_t len = 0;
    while (len < N && value[len]) ++len;
    return {value, len};
}

inline bool coordinates(CmpWriter& out, bool present, int32_t lat, int32_t lon)
{
    return present && ::communication::position::validE7(lat, lon)
               ? out.signedInteger(lat) && out.signedInteger(lon)
               : out.nil() && out.nil();
}

// Borrow one directory record at a time. The address is the public routing
// identity. A provisional short number is never a substitute for a key.
class PeerPage final : public chat::IMeshPeerDirectoryVisitor
{
  public:
    PeerPage(CmpWriter& writer, uint32_t offset, chat::MeshProtocol protocol)
        : out_(writer), skip_(offset), protocol_(protocol) {}

    bool visit(const chat::MeshPeerRecord& record) override
    {
        if (found_) return false;
        const auto& identity = record.identity;
        if (identity.protocol != protocol_ || !record.valid || !chat::meshPeerIsStableContactIdentity(identity))
            return true;
        if (skip_)
        {
            --skip_;
            return true;
        }
        found_ = true;
        ByteView address{};
        if (identity.kind == chat::MeshPeerIdentityKind::PublicKey)
            address = {identity.public_key, identity.public_key_len};
        if (identity.kind == chat::MeshPeerIdentityKind::ReticulumDestination)
            address = {identity.reticulum.destination_hash, chat::kReticulumPeerHashSize};
        const auto* node = protocol_ == chat::MeshProtocol::MeshCore     ? &record.meshcore.node
                           : protocol_ == chat::MeshProtocol::Meshtastic ? &record.meshtastic.node
                                                                         : nullptr;
        const auto& obs = record.observations;
        const auto& pos = obs.position;
        const bool contact = chat::meshPeerIsContact(record) ||
                             (protocol_ == chat::MeshProtocol::Reticulum &&
                              (record.source == chat::MeshPeerSource::Manual || record.source == chat::MeshPeerSource::Import));
        const unsigned flags = (contact ? 1U : 0U) | (record.flags.ignored ? 2U : 0U);
        good_ = out_.array(13) && out_.unsignedInteger(chat::meshPeerProjectedNodeId(record)) &&
                out_.binary(address) && out_.text(boundedName(record.display_name)) &&
                out_.text(node ? boundedName(node->short_name) : std::string_view{}) && out_.text(boundedName(record.user_alias)) &&
                out_.unsignedInteger(flags) && out_.unsignedInteger(record.last_seen_s) &&
                out_.unsignedInteger(node ? node->channel : 255) && out_.unsignedInteger(node ? node->hops_away : 255) &&
                coordinates(out_, obs.has_position && pos.valid, pos.latitude_i, pos.longitude_i) &&
                (obs.has_rssi && obs.rssi >= -300 && obs.rssi <= 300 ? out_.signedInteger(int32_t(obs.rssi * 10)) : out_.nil()) &&
                (obs.has_snr && obs.snr >= -300 && obs.snr <= 300 ? out_.signedInteger(int32_t(obs.snr * 10)) : out_.nil());
        return false;
    }

    Status finish()
    {
        if (skip_) return Status::Conflict;
        return (found_ ? good_ : out_.nil()) ? Status::Ok : Status::LimitExceeded;
    }

  private:
    CmpWriter& out_;
    uint32_t skip_;
    chat::MeshProtocol protocol_;
    bool found_ = false;
    bool good_ = false;
};

struct Request
{
    uint64_t index = 0, channel = 0, peer = 0, stamp = 0, offset = 0, byte_offset = 0, latest = 0;
    ByteView destination{};
};

inline Status decode(const management::EnvelopeView& packet, const uint8_t* store, const uint8_t* context,
                     bool history, Request& request)
{
    CmpReader reader({packet.body, packet.body_size});
    ByteView expected_store{}, expected_context{};
    size_t count = 0;
    if (!reader.array(count, 10) || count != (history ? 10U : 3U) ||
        !id(reader, expected_store) || !id(reader, expected_context) ||
        !reader.unsignedInteger(request.index) || request.index > UINT32_MAX) return Status::InvalidField;
    if (history && (!reader.unsignedInteger(request.channel) || request.channel > UINT8_MAX ||
                    !reader.unsignedInteger(request.peer) || request.peer > UINT32_MAX ||
                    !reader.binary(request.destination, chat::kReticulumPeerHashSize) ||
                    !reader.unsignedInteger(request.stamp) || request.stamp > UINT32_MAX ||
                    !reader.unsignedInteger(request.offset) || request.offset > UINT32_MAX ||
                    !reader.unsignedInteger(request.byte_offset) || request.byte_offset > UINT16_MAX ||
                    !reader.unsignedInteger(request.latest) || !request.latest)) return Status::InvalidField;
    if (!reader.finished()) return Status::InvalidField;
    if (!store || !context || std::memcmp(store, expected_store.data, kIdSize) ||
        std::memcmp(context, expected_context.data, kIdSize)) return Status::StaleIdentity;
    return Status::Ok;
}

inline bool validThread(const chat::read::StoredConversation& row, chat::MeshProtocol owner)
{
    const auto& id = row.id;
    if (!row.latest_sequence || !row.message_count || id.protocol != owner ||
        !chat::infra::validMeshChannel(owner, id.channel)) return false;
    if (owner == chat::MeshProtocol::Reticulum)
        return chat::hasReticulumDestinationIdentity(id.reticulum_identity) &&
               !chat::isAllZeroKeyBytes(id.reticulum_identity.destination_hash, chat::kReticulumPeerHashSize);
    return !id.reticulum_identity.valid && id.peer != UINT32_MAX;
}

inline Status encodeMessage(CmpWriter& out, const chat::ChatMessage& msg, const Request& request)
{
    if (msg.text.size() > UINT16_MAX) return Status::LimitExceeded;
    if (request.byte_offset && request.byte_offset >= msg.text.size()) return Status::Conflict;
    const auto count = std::min<size_t>(300, msg.text.size() - size_t(request.byte_offset));
    const bool ok = out.array(10) && out.unsignedInteger(msg.from) && out.unsignedInteger(msg.msg_id) &&
                    out.unsignedInteger(msg.timestamp) && out.unsignedInteger(uint8_t(msg.status)) &&
                    coordinates(out, msg.has_geo, msg.geo_lat_e7, msg.geo_lon_e7) &&
                    out.unsignedInteger(msg.text.size()) && out.unsignedInteger(request.byte_offset) &&
                    out.binary({reinterpret_cast<const uint8_t*>(msg.text.data()) + request.byte_offset, count}) &&
                    (chat::hasReticulumLxmfMessageHash(msg) ? out.binary({msg.reticulum_lxmf_hash, chat::kReticulumLxmfHashSize}) : out.nil());
    return ok ? Status::Ok : Status::LimitExceeded;
}

template <typename Service>
Status threadPage(Service& service, chat::MeshProtocol owner, bool history, const Request& request, CmpWriter& writer)
{
    if (!service.isDataReady()) return Status::Busy;
    size_t total = 0;
    chat::read::StoredConversation row;
    if (!service.readStoredConversation(owner, request.index, row, total)) return Status::Busy;
    if (request.index >= total)
    {
        if (history || request.index != total) return Status::Conflict;
        return writer.array(3) && writer.unsignedInteger(total) && writer.unsignedInteger(total) && writer.nil()
                   ? Status::Ok
                   : Status::LimitExceeded;
    }
    if (!validThread(row, owner)) return Status::Conflict;

    const auto& key = row.id;
    const bool rt = owner == chat::MeshProtocol::Reticulum;
    // MC stores a local thread number. It conveys no identity or authority
    // to message a peer currently advertising the same numeric projection.
    const auto peer = rt ? 0U : key.peer;
    const ByteView hash{key.reticulum_identity.destination_hash, rt ? chat::kReticulumPeerHashSize : 0U};
    if (!history)
    {
        const bool ok = writer.array(3) && writer.unsignedInteger(request.index) && writer.unsignedInteger(total) &&
                        writer.array(7) && writer.unsignedInteger(uint8_t(key.channel)) && writer.unsignedInteger(peer) &&
                        writer.binary(hash) && writer.text(chat::fallbackConversationName(key)) &&
                        writer.unsignedInteger(row.last_timestamp) && writer.unsignedInteger(row.unread) &&
                        writer.unsignedInteger(row.latest_sequence);
        return ok ? Status::Ok : Status::LimitExceeded;
    }

    // Consume all borrowed request bytes before touching the reply buffer.
    if (request.channel != uint8_t(key.channel) || request.peer != peer || request.stamp != row.last_timestamp ||
        request.latest != row.latest_sequence || request.offset > row.message_count ||
        request.destination.size != hash.size ||
        (hash.size && std::memcmp(request.destination.data, hash.data, hash.size))) return Status::Conflict;
    const auto page = service.readStoredMessage(key, request.offset, total);
    if (total != row.message_count || page.size() != (request.offset == total ? 0U : 1U)) return Status::Conflict;
    if (page.empty() && request.byte_offset) return Status::Conflict;
    if (!page.empty())
    {
        const auto& message = page.front();
        if (!message.store_sequence || !(chat::conversationIdForMessage(message) == key) ||
            message.reticulum_identity.valid != rt || (!request.offset && message.store_sequence != request.latest))
            return Status::Conflict;
    }

    // A new row can arrive while the payload is read. Revalidate the same
    // stored window, including the tail sequence for same-second arrivals.
    chat::read::StoredConversation after;
    size_t current_total = 0;
    if (!service.readStoredConversation(owner, request.index, after, current_total)) return Status::Busy;
    if (request.index >= current_total || !(after.id == key) || after.latest_sequence != row.latest_sequence ||
        after.message_count != row.message_count || after.last_timestamp != row.last_timestamp)
        return Status::Conflict;
    if (!writer.array(3) || !writer.unsignedInteger(request.offset) || !writer.unsignedInteger(total))
        return Status::LimitExceeded;
    if (page.empty()) return writer.nil() ? Status::Ok : Status::LimitExceeded;
    return encodeMessage(writer, page.front(), request);
}

template <typename Messaging>
Status read(Messaging& app, const management::EnvelopeView& packet, const uint8_t* store,
            const uint8_t* context, chat::MeshProtocol protocol, uint8_t* output, size_t capacity, size_t& written)
{
    written = 0;
    const auto operation = static_cast<Operation>(packet.code);
    const bool history = operation == Operation::ChatHistory;
    if ((!history && operation != Operation::ChatConversations && operation != Operation::ChatPeers) ||
        !supportsProtocol(static_cast<uint8_t>(protocol))) return Status::Unsupported;
    Request request;
    const auto parsed = decode(packet, store, context, history, request);
    if (parsed != Status::Ok) return parsed;
    auto& service = app.getChatService();
    auto& contacts = app.getContactService();
    const auto current = [&]()
    { return service.getActiveProtocol() == protocol && contacts.getActiveProtocol() == protocol; };
    if (!current()) return Status::StaleIdentity;
    CmpWriter writer(output, capacity);
    Status status;
    if (operation == Operation::ChatPeers)
    {
        if (!writer.array(2) || !writer.unsignedInteger(request.index)) return Status::LimitExceeded;
        PeerPage page(writer, static_cast<uint32_t>(request.index), protocol);
        const auto result = contacts.visitCurrentPeers(page);
        if (result.succeeded()) status = page.finish();
        else status = result.code == chat::MeshPeerDirectoryStatusCode::Busy ? Status::Busy : Status::StorageUnavailable;
    }
    else status = threadPage(service, protocol, history, request, writer);
    if (!current()) return Status::StaleIdentity;
    if (status == Status::Ok) written = writer.size();
    return status;
}
} // namespace hostlink::chat_sync
