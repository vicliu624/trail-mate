#include "uconsole/uconsole_chat_workspace_model.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "app/linux_app_services.h"
#include "chat/domain/contact_types.h"
#include "chat/domain/conversation_name.h"
#include "chat/infra/mesh_protocol_utils.h"
#include "chat/infra/peer_chat_target.h"
#include "chat/ports/i_mesh_adapter.h"
#include "chat/usecase/channel_policy.h"
#include "chat/usecase/chat_service.h"
#include "chat/usecase/contact_service.h"
#include "chat/usecase/node_observations.h"
#include "chat/usecase/peer_actions.h"
#include "chat/usecase/position_actions.h"
#include "platform/ui/gps_runtime.h"
#include "sys/clock.h"

namespace trailmate::uconsole
{
namespace
{

[[nodiscard]] const char* protocolLabel(::chat::MeshProtocol protocol) noexcept
{
    return ::chat::infra::meshProtocolName(protocol);
}

[[nodiscard]] const char* statusLabel(::chat::MessageStatus status) noexcept
{
    switch (status)
    {
    case ::chat::MessageStatus::Incoming:
        return "received";
    case ::chat::MessageStatus::Queued:
        return "queued";
    case ::chat::MessageStatus::Sent:
        return "sent";
    case ::chat::MessageStatus::Failed:
        return "failed";
    case ::chat::MessageStatus::Delivered:
        return "delivered";
    }
    return "unknown";
}

[[nodiscard]] std::string formatNodeId(std::uint32_t node_id)
{
    char buffer[16] = {};
    std::snprintf(buffer, sizeof(buffer), "%08lX",
                  static_cast<unsigned long>(node_id));
    return buffer;
}

[[nodiscard]] std::string formatNodeLabel(std::uint32_t node_id)
{
    return "0x" + formatNodeId(node_id);
}

[[nodiscard]] std::string contactDisplayName(
    const ::chat::contacts::ContactService& contacts,
    ::chat::NodeId node_id)
{
    if (node_id == 0)
    {
        return {};
    }
    if (const auto* node = contacts.getPeerByNodeId(node_id))
    {
        if (!node->display_name.empty())
        {
            return node->display_name;
        }
        if (node->short_name[0] != '\0')
        {
            return std::string(node->short_name);
        }
        if (node->long_name[0] != '\0')
        {
            return std::string(node->long_name);
        }
    }
    const std::string stored = contacts.getContactName(node_id);
    if (!stored.empty())
    {
        return stored;
    }
    return {};
}

[[nodiscard]] std::string displayNameOrId(
    const ::chat::contacts::ContactService& contacts,
    ::chat::NodeId node_id)
{
    const std::string name = contactDisplayName(contacts, node_id);
    return name.empty() ? formatNodeLabel(node_id) : name;
}

[[nodiscard]] std::string formatChannel(const ::chat::ConversationId& conversation)
{
    const auto channel = conversation.channel;
    if (conversation.protocol == ::chat::MeshProtocol::MeshCore)
        return "Slot " + std::to_string(static_cast<unsigned>(channel));
    switch (channel)
    {
    case ::chat::ChannelId::PRIMARY:
        return "Primary";
    case ::chat::ChannelId::SECONDARY:
        return "Secondary";
    case ::chat::ChannelId::TEAM:
        return "Team";
    case ::chat::ChannelId::MAX_CHANNELS:
        return "Channel";
    }
    return "Channel " + std::to_string(static_cast<unsigned>(channel));
}

[[nodiscard]] std::string formatAge(std::uint32_t timestamp)
{
    if (timestamp == 0) return "no activity";

    const std::uint32_t now = sys::epoch_seconds_now();
    if (timestamp >= now) return "now";

    const std::uint32_t age = now - timestamp;
    if (age < 60U) return "now";
    if (age < 3600U)
    {
        char buffer[24] = {};
        std::snprintf(buffer, sizeof(buffer), "%lum ago",
                      static_cast<unsigned long>(age / 60U));
        return buffer;
    }
    if (age < 86400U)
    {
        char buffer[24] = {};
        std::snprintf(buffer, sizeof(buffer), "%luh ago",
                      static_cast<unsigned long>(age / 3600U));
        return buffer;
    }

    char buffer[24] = {};
    std::snprintf(buffer, sizeof(buffer), "%lud ago",
                  static_cast<unsigned long>(age / 86400U));
    return buffer;
}

[[nodiscard]] double degToRad(double degrees)
{
    return degrees * 3.14159265358979323846 / 180.0;
}

[[nodiscard]] double distanceMeters(double lat_a,
                                    double lon_a,
                                    double lat_b,
                                    double lon_b)
{
    constexpr double kEarthRadiusM = 6371000.0;
    const double d_lat = degToRad(lat_b - lat_a);
    const double d_lon = degToRad(lon_b - lon_a);
    const double a =
        std::sin(d_lat / 2.0) * std::sin(d_lat / 2.0) +
        std::cos(degToRad(lat_a)) * std::cos(degToRad(lat_b)) *
            std::sin(d_lon / 2.0) * std::sin(d_lon / 2.0);
    const double c = 2.0 * std::atan2(std::sqrt(a), std::sqrt(1.0 - a));
    return kEarthRadiusM * c;
}

[[nodiscard]] double bearingDegrees(double from_lat,
                                    double from_lon,
                                    double to_lat,
                                    double to_lon)
{
    const double lat1 = degToRad(from_lat);
    const double lat2 = degToRad(to_lat);
    const double d_lon = degToRad(to_lon - from_lon);
    const double y = std::sin(d_lon) * std::cos(lat2);
    const double x = std::cos(lat1) * std::sin(lat2) -
                     std::sin(lat1) * std::cos(lat2) * std::cos(d_lon);
    double bearing = std::atan2(y, x) * 180.0 / 3.14159265358979323846;
    if (bearing < 0.0)
    {
        bearing += 360.0;
    }
    return bearing;
}

[[nodiscard]] std::string formatDistance(double meters)
{
    if (!std::isfinite(meters) || meters < 0.0)
    {
        return "distance ?";
    }
    if (meters < 1000.0)
    {
        char buffer[24] = {};
        std::snprintf(buffer, sizeof(buffer), "%.0f m", meters);
        return buffer;
    }
    char buffer[24] = {};
    std::snprintf(buffer, sizeof(buffer), "%.1f km", meters / 1000.0);
    return buffer;
}

[[nodiscard]] const char* contactProtocolLabel(
    ::chat::contacts::NodeProtocolType protocol) noexcept
{
    return ::chat::infra::nodeProtocolName(protocol);
}

[[nodiscard]] std::string formatCoordinate(std::int32_t value_e7)
{
    char buffer[24] = {};
    std::snprintf(buffer,
                  sizeof(buffer),
                  "%.5f",
                  static_cast<double>(value_e7) / 10000000.0);
    return buffer;
}

[[nodiscard]] const char* roleLabel(::chat::contacts::NodeRoleType role) noexcept
{
    using Role = ::chat::contacts::NodeRoleType;
    switch (role)
    {
    case Role::Client:
        return "Client";
    case Role::ClientMute:
        return "Client mute";
    case Role::Router:
        return "Router";
    case Role::RouterClient:
        return "Router client";
    case Role::Repeater:
        return "Repeater";
    case Role::Tracker:
        return "Tracker";
    case Role::Sensor:
        return "Sensor";
    case Role::Tak:
        return "TAK";
    case Role::ClientHidden:
        return "Client hidden";
    case Role::LostAndFound:
        return "Lost and found";
    case Role::TakTracker:
        return "TAK tracker";
    case Role::RouterLate:
        return "Router late";
    case Role::ClientBase:
        return "Client base";
    case Role::Unknown:
    default:
        return "Unknown";
    }
}

[[nodiscard]] std::string formatNodeInfoId(std::uint32_t node_id)
{
    char buffer[16] = {};
    if (node_id <= 0xFFFFFFUL)
    {
        std::snprintf(buffer,
                      sizeof(buffer),
                      "!%06lX",
                      static_cast<unsigned long>(node_id));
    }
    else
    {
        std::snprintf(buffer,
                      sizeof(buffer),
                      "!%08lX",
                      static_cast<unsigned long>(node_id));
    }
    return buffer;
}

[[nodiscard]] std::string formatMacAddress(const std::uint8_t mac[6])
{
    char buffer[24] = {};
    std::snprintf(buffer,
                  sizeof(buffer),
                  "%02X:%02X:%02X:%02X:%02X:%02X",
                  mac[0],
                  mac[1],
                  mac[2],
                  mac[3],
                  mac[4],
                  mac[5]);
    return buffer;
}

[[nodiscard]] std::string formatFloatValue(double value,
                                           const char* suffix,
                                           int precision)
{
    if (!std::isfinite(value))
    {
        return "?";
    }
    char format[16] = {};
    std::snprintf(format, sizeof(format), "%%.%df%%s", precision);
    char buffer[40] = {};
    std::snprintf(buffer, sizeof(buffer), format, value, suffix ? suffix : "");
    return buffer;
}

[[nodiscard]] std::string formatDop(std::uint32_t value)
{
    if (value == 0)
    {
        return "?";
    }
    char buffer[24] = {};
    std::snprintf(buffer,
                  sizeof(buffer),
                  "%.2f",
                  static_cast<double>(value) / 100.0);
    return buffer;
}

void appendDetailRow(ChatNodeDetailSection& section,
                     std::string label,
                     std::string value,
                     bool attention = false)
{
    if (value.empty())
    {
        return;
    }
    section.rows.push_back(
        ChatNodeDetailRow{std::move(label), std::move(value), attention});
}

void appendDetailSection(ChatNodeDetailSnapshot& out,
                         ChatNodeDetailSection section)
{
    if (!section.rows.empty())
    {
        out.sections.push_back(std::move(section));
    }
}

[[nodiscard]] ChatNodeInfoItem makeNodeInfoItem(
    const ::chat::contacts::PeerDirectoryItem& node, const ::chat::contacts::ContactService& contacts)
{
    ChatNodeInfoItem item{};
    item.node_id = node.node_id;
    item.peer = ::chat::contacts::browseEntry(node);
    item.can_message = ::chat::contacts::describePeer(node, contacts.hasUniqueAddress(item.peer)).capabilities.message;
    item.title = node.display_name.empty() ? formatNodeLabel(node.node_id)
                                           : node.display_name;
    item.subtitle = node.long_name[0] != '\0' ? std::string(node.long_name)
                                              : formatNodeLabel(node.node_id);
    item.via_mqtt = node.via_mqtt;
    item.has_position = ::chat::contacts::observations::validReport(node.position);
    item.is_contact = node.is_contact;
    item.is_ignored = node.is_ignored;
    item.has_public_key = node.has_public_key;
    item.key_verified = node.key_manually_verified;

    item.status = std::string(contactProtocolLabel(node.protocol)) + " / " +
                  (node.via_mqtt ? "MQTT" : "LoRa") + " / " +
                  formatAge(node.last_seen);
    if (node.is_ignored)
    {
        item.status += " / ignored";
    }
    if (node.has_public_key)
    {
        item.status += node.key_manually_verified ? " / key trusted"
                                                  : " / key unverified";
    }

    const std::string hops = node.hops_away == 0xFF
                                 ? "?"
                                 : std::to_string(node.hops_away);
    const std::string channel =
        node.channel == 0xFF ? "?" : std::to_string(node.channel);
    char signal[112] = {};
    std::snprintf(signal,
                  sizeof(signal),
                  "RSSI %.1f dBm / SNR %.1f dB / hops %s / ch %s",
                  static_cast<double>(node.rssi),
                  static_cast<double>(node.snr),
                  hops.c_str(),
                  channel.c_str());
    item.signal = signal;

    if (item.has_position)
    {
        item.position = formatCoordinate(node.position.latitude_i) + ", " +
                        formatCoordinate(node.position.longitude_i);
        if (node.position.has_altitude)
        {
            item.position += " / ";
            item.position += std::to_string(node.position.altitude);
            item.position += " m";
        }
    }
    else
    {
        item.position = "No position packet stored.";
    }
    return item;
}

[[nodiscard]] std::string trimCopy(const std::string& text)
{
    const auto is_space = [](unsigned char ch)
    {
        return std::isspace(ch) != 0;
    };

    auto begin = std::find_if_not(text.begin(), text.end(), is_space);
    auto end = std::find_if_not(text.rbegin(), text.rend(), is_space).base();
    if (begin >= end) return {};
    return std::string(begin, end);
}

[[nodiscard]] bool sameConversation(const ::chat::ConversationId& left,
                                    const ::chat::ConversationId& right) noexcept
{
    return left == right;
}

[[nodiscard]] std::string titleForConversation(
    const ::chat::ConversationId& id,
    const std::string& stored_name,
    const ::chat::contacts::ContactService& contacts)
{
    if (!stored_name.empty() && stored_name != "Broadcast") return stored_name;
    if (::chat::hasReticulumDestinationIdentity(id.reticulum_identity))
        return ::chat::fallbackConversationName(id);
    if (id.peer == 0)
    {
        return ::chat::channels::channelCount(id.protocol) ? formatChannel(id) + " broadcast" : "Destination required";
    }
    return displayNameOrId(contacts, id.peer);
}

[[nodiscard]] std::string metaForConversation(
    const ::chat::ConversationMeta& conversation,
    const ::chat::contacts::ContactService& contacts)
{
    std::string meta = protocolLabel(conversation.id.protocol);
    meta += " / ";
    meta += formatChannel(conversation.id);
    if (conversation.id.peer != 0)
    {
        meta += " / ";
        meta += formatNodeLabel(conversation.id.peer);
        if (const auto* node = contacts.getPeerByNodeId(conversation.id.peer))
        {
            meta += node->via_mqtt ? " / MQTT" : " / LoRa";
        }
    }
    meta += " / ";
    meta += formatAge(conversation.last_timestamp);
    if (conversation.unread > 0)
    {
        char buffer[32] = {};
        std::snprintf(buffer, sizeof(buffer), " / %d unread",
                      conversation.unread);
        meta += buffer;
    }
    return meta;
}

[[nodiscard]] const ::chat::contacts::PeerDirectoryItem* nodeForConversation(
    const ::chat::ConversationId& id,
    const ::chat::contacts::ContactService& contacts)
{
    if (id.peer == 0)
    {
        return nullptr;
    }
    const auto* node = contacts.getPeerByNodeId(id.peer);
    return node && ::chat::infra::meshProtocolFromNodeProtocol(node->protocol) == id.protocol ? node : nullptr;
}

[[nodiscard]] std::string groupForConversation(
    const ::chat::ConversationMeta& conversation,
    const ::chat::contacts::PeerDirectoryItem* node)
{
    if (conversation.id.channel == ::chat::ChannelId::TEAM)
    {
        return "Team";
    }
    if (!::chat::infra::isDirectThread(conversation.id))
    {
        return "Broadcast";
    }
    if (node != nullptr && node->is_contact)
    {
        return "Contacts";
    }
    return "Nearby";
}

[[nodiscard]] std::string factsForConversation(
    const ::chat::ConversationMeta& conversation,
    const ::chat::contacts::PeerDirectoryItem* node,
    bool has_local_gps,
    double local_lat,
    double local_lon)
{
    if (!::chat::infra::isDirectThread(conversation.id))
    {
        return "broadcast / channel-wide";
    }
    if (node == nullptr)
    {
        return "node facts pending";
    }

    std::string facts = "hops ";
    facts += node->hops_away == 0xFF ? "?" : std::to_string(node->hops_away);
    facts += " / ";
    facts += formatAge(node->last_seen);
    facts += " / ";
    facts += node->via_mqtt ? "MQTT" : "LoRa";
    if (has_local_gps && ::chat::contacts::observations::validReport(node->position))
    {
        const double lat =
            static_cast<double>(node->position.latitude_i) / 10000000.0;
        const double lon =
            static_cast<double>(node->position.longitude_i) / 10000000.0;
        facts += " / ";
        facts += formatDistance(distanceMeters(local_lat, local_lon, lat, lon));
    }
    return facts;
}

[[nodiscard]] ChatConversationItem makeConversationItem(
    const ::chat::ConversationMeta& conversation,
    const ::chat::ConversationId& active,
    const ::chat::contacts::ContactService& contacts,
    bool has_local_gps,
    double local_lat,
    double local_lon)
{
    ChatConversationItem item{};
    item.id = conversation.id;
    const auto* node = nodeForConversation(conversation.id, contacts);
    item.group = groupForConversation(conversation, node);
    item.title = titleForConversation(conversation.id, conversation.name,
                                      contacts);
    if (!conversation.preview.empty())
    {
        item.preview = conversation.preview;
    }
    else if (!::chat::infra::isDirectThread(conversation.id))
    {
        item.preview = "No messages in this thread yet.";
    }
    item.meta = metaForConversation(conversation, contacts);
    item.facts = factsForConversation(conversation,
                                      node,
                                      has_local_gps,
                                      local_lat,
                                      local_lon);
    item.unread = conversation.unread;
    item.direct = ::chat::infra::isDirectThread(conversation.id);
    item.team = conversation.id.channel == ::chat::ChannelId::TEAM;
    item.broadcast = !item.direct && !item.team;
    item.contact = node != nullptr && node->is_contact;
    if (node != nullptr)
    {
        item.last_seen = node->last_seen;
        item.hops_away = node->hops_away;
        if (has_local_gps && ::chat::contacts::observations::validReport(node->position))
        {
            const double lat =
                static_cast<double>(node->position.latitude_i) / 10000000.0;
            const double lon =
                static_cast<double>(node->position.longitude_i) / 10000000.0;
            item.distance_m = distanceMeters(local_lat, local_lon, lat, lon);
            item.has_distance = std::isfinite(item.distance_m);
        }
    }
    item.active = sameConversation(conversation.id, active);
    return item;
}

void sortConversations(std::vector<::chat::ConversationMeta>& conversations,
                       ChatThreadSortMode sort_mode,
                       const ::chat::contacts::ContactService& contacts,
                       bool has_local_gps,
                       double local_lat,
                       double local_lon)
{
    auto distance_for = [&](const ::chat::ConversationMeta& conversation)
    {
        const auto* node = nodeForConversation(conversation.id, contacts);
        if (!has_local_gps || node == nullptr || !::chat::contacts::observations::validReport(node->position))
        {
            return std::numeric_limits<double>::infinity();
        }
        const double lat =
            static_cast<double>(node->position.latitude_i) / 10000000.0;
        const double lon =
            static_cast<double>(node->position.longitude_i) / 10000000.0;
        return distanceMeters(local_lat, local_lon, lat, lon);
    };
    auto hops_for = [&](const ::chat::ConversationMeta& conversation)
    {
        const auto* node = nodeForConversation(conversation.id, contacts);
        if (node == nullptr || node->hops_away == 0xFF)
        {
            return 0xFF;
        }
        return static_cast<int>(node->hops_away);
    };
    auto last_seen_for = [&](const ::chat::ConversationMeta& conversation)
    {
        const auto* node = nodeForConversation(conversation.id, contacts);
        return node == nullptr ? conversation.last_timestamp : node->last_seen;
    };

    std::stable_sort(conversations.begin(),
                     conversations.end(),
                     [&](const auto& left, const auto& right)
                     {
                         switch (sort_mode)
                         {
                         case ChatThreadSortMode::Hops:
                             if (hops_for(left) != hops_for(right))
                             {
                                 return hops_for(left) < hops_for(right);
                             }
                             break;
                         case ChatThreadSortMode::Distance:
                             if (distance_for(left) != distance_for(right))
                             {
                                 return distance_for(left) < distance_for(right);
                             }
                             break;
                         case ChatThreadSortMode::LastSeen:
                             if (last_seen_for(left) != last_seen_for(right))
                             {
                                 return last_seen_for(left) > last_seen_for(right);
                             }
                             break;
                         case ChatThreadSortMode::Recent:
                         default:
                             break;
                         }
                         return left.last_timestamp > right.last_timestamp;
                     });
}

[[nodiscard]] std::string unreadSenderSummary(
    ::chat::ChatService& chat_service,
    const ::chat::ConversationMeta& conversation,
    const ::chat::contacts::ContactService& contacts)
{
    if (conversation.unread <= 0)
    {
        return {};
    }

    auto messages = ::chat::native::history(chat_service, conversation.id, 64);
    std::vector<::chat::NodeId> senders{};
    senders.reserve(static_cast<std::size_t>(conversation.unread));
    int remaining = conversation.unread;
    for (auto it = messages.rbegin(); it != messages.rend() && remaining > 0;
         ++it)
    {
        if (it->status != ::chat::MessageStatus::Incoming)
        {
            continue;
        }
        --remaining;
        if (it->from == 0)
        {
            continue;
        }
        if (std::find(senders.begin(), senders.end(), it->from) ==
            senders.end())
        {
            senders.push_back(it->from);
        }
    }

    if (senders.empty())
    {
        return "Unread";
    }

    std::string out = "Unread from " +
                      displayNameOrId(contacts, senders.front());
    if (senders.size() > 1U)
    {
        out += " +";
        out += std::to_string(senders.size() - 1U);
    }
    return out;
}

[[nodiscard]] const char* ingressTransportLabel(::chat::RxOrigin origin)
{
    switch (origin)
    {
    case ::chat::RxOrigin::Mesh:
    case ::chat::RxOrigin::LoRa:
        return "LoRa";
    case ::chat::RxOrigin::External:
    case ::chat::RxOrigin::WiFi:
        return "Wi-Fi";
    case ::chat::RxOrigin::Unknown:
        break;
    }
    return nullptr;
}

[[nodiscard]] ChatMessageItem makeMessageItem(
    const ::chat::ChatMessage& message,
    ::chat::NodeId self_node,
    const ::chat::contacts::ContactService& contacts)
{
    ChatMessageItem item{};
    item.outgoing = message.from == 0 || message.from == self_node;
    item.failed = message.status == ::chat::MessageStatus::Failed;
    item.sender =
        item.outgoing ? "You" : displayNameOrId(contacts, message.from);
    item.text = message.text.empty() ? "(empty)" : message.text;
    item.meta = statusLabel(message.status);
    item.meta += " / ";
    item.meta += formatAge(message.timestamp);
    const char* ingress_label =
        !item.outgoing ? ingressTransportLabel(message.rx_origin) : nullptr;
    if (ingress_label && ingress_label[0] != '\0')
    {
        item.meta += " / ";
        item.meta += ingress_label;
    }
    if (message.msg_id != 0)
    {
        char buffer[32] = {};
        std::snprintf(buffer, sizeof(buffer), " / #%08lX",
                      static_cast<unsigned long>(message.msg_id));
        item.meta += buffer;
    }
    if (!item.outgoing && message.from != 0)
    {
        item.meta += " / ";
        item.meta += formatNodeLabel(message.from);
    }
    return item;
}

[[nodiscard]] ::chat::ConversationMeta makeSyntheticPrimary(
    const ::chat::ConversationId& id)
{
    ::chat::ConversationMeta conversation{};
    conversation.id = id;
    conversation.name = "Broadcast";
    conversation.preview = "No messages in this thread yet.";
    conversation.last_timestamp = 0;
    conversation.unread = 0;
    return conversation;
}

void appendNodeConversationIfMissing(
    std::vector<::chat::ConversationMeta>& conversations,
    const ::chat::contacts::PeerDirectoryItem& node,
    ::chat::MeshProtocol active)
{
    ::chat::ConversationMeta conversation{};
    if (!::chat::infra::peerChatTarget(node, active, conversation.id) ||
        std::any_of(conversations.begin(), conversations.end(), [&](const auto& row)
                    { return row.id == conversation.id; }))
    {
        return;
    }

    conversation.name = node.display_name;
    if (conversation.name.empty())
        conversation.name = conversation.id.peer ? formatNodeLabel(node.node_id) : ::chat::fallbackConversationName(conversation.id);
    conversation.preview.clear();
    conversation.last_timestamp = node.last_seen;
    conversation.unread = 0;
    conversations.push_back(std::move(conversation));
}

} // namespace

UConsoleChatWorkspaceModel::UConsoleChatWorkspaceModel(
    linux_app::LinuxAppServices& services)
    : services_(services)
{
}

ChatWorkspaceSnapshot UConsoleChatWorkspaceModel::snapshot(
    std::size_t conversation_limit,
    std::size_t message_limit,
    ChatThreadSortMode sort_mode)
{
    ensureActiveConversation();

    ChatWorkspaceSnapshot out{};
    out.active_conversation = active_conversation_;
    out.active_peer = ::chat::native::recipientFor(active_conversation_, active_peer_);
    out.action_status = action_status_;
    out.total_unread = services_.chat().getTotalUnread();
    out.can_send = canSendActiveConversation();
    const bool target_current = out.can_send || currentRecipient();
    const auto* adapter = services_.meshAdapter();
    auto& contacts = services_.contacts();
    const auto gps = ::platform::ui::gps::get_data();
    const bool has_local_gps = ::communication::position::currentDevice(gps);
    const double local_lat = gps.lat;
    const double local_lon = gps.lng;
    namespace actions = ::chat::position_actions;
    const auto available = [&](actions::MessageKind kind)
    {
        return target_current && actions::checkCurrent(kind, active_conversation_, services_.config(), adapter, gps) == actions::Status::Ready;
    };
    out.can_send_position = available(actions::MessageKind::PositionReport);
    out.can_send_poi = available(actions::MessageKind::Waypoint);

    std::size_t total = 0;
    auto conversations =
        loadConversationPage(conversation_limit, &total, sort_mode, message_limit ? nullptr : &out.nodes);
    out.total_conversations = total;

    if (!conversations.empty())
    {
        const bool active_visible =
            std::any_of(conversations.begin(), conversations.end(),
                        [this](const auto& conversation)
                        {
                            return sameConversation(conversation.id,
                                                    active_conversation_);
                        });
        if (!active_visible)
        {
            auto active_meta = makeSyntheticPrimary(active_conversation_);
            active_meta.name =
                titleForConversation(active_conversation_, {}, contacts);
            conversations.insert(conversations.begin(), std::move(active_meta));
        }
    }

    out.conversations.reserve(conversations.size());
    displayed_conversations_.clear();
    displayed_conversations_.reserve(conversations.size());
    for (const auto& conversation : conversations)
    {
        ChatConversationItem item = makeConversationItem(conversation,
                                                         active_conversation_,
                                                         contacts,
                                                         has_local_gps,
                                                         local_lat,
                                                         local_lon);
        item.unread_source =
            unreadSenderSummary(services_.chat(), conversation, contacts);
        item.peer = bindConversation(conversation.id).peer;
        displayed_conversations_.push_back(item);
        out.conversations.push_back(std::move(item));
    }

    auto active_it =
        std::find_if(conversations.begin(), conversations.end(),
                     [this](const auto& conversation)
                     {
                         return sameConversation(conversation.id,
                                                 active_conversation_);
                     });
    if (active_it != conversations.end())
    {
        out.active_title =
            titleForConversation(active_it->id, active_it->name, contacts);
        out.active_meta = metaForConversation(*active_it, contacts);
    }
    else
    {
        out.active_title = titleForConversation(active_conversation_, {},
                                                contacts);
        out.active_meta = protocolLabel(active_conversation_.protocol);
    }

    auto messages = ::chat::native::history(services_.chat(), active_conversation_, message_limit);
    out.messages.reserve(messages.size());
    const ::chat::NodeId self_node = services_.selfNodeId();
    for (const auto& message : messages)
    {
        if (message.status == ::chat::MessageStatus::Incoming)
        {
            out.incoming.observe(message);
            out.incoming_row = out.messages.size();
        }
        out.messages.push_back(makeMessageItem(message, self_node, contacts));
        const ::chat::NodeId sender =
            message.from == 0 || message.from == self_node ? 0 : message.from;
        if (sender == 0)
        {
            continue;
        }
        const bool already_listed =
            std::any_of(out.nodes.begin(),
                        out.nodes.end(),
                        [sender](const auto& node)
                        {
                            return node.node_id == sender;
                        });
        if (!already_listed && out.nodes.size() < 5U)
        {
            if (const auto* node = contacts.getPeerByNodeId(sender))
            {
                out.nodes.push_back(makeNodeInfoItem(*node, contacts));
            }
        }
    }

    if (message_limit && out.active_peer.key().isValid() &&
        std::none_of(out.nodes.begin(), out.nodes.end(), [&out](const auto& node)
                     { return node.peer.samePeer(out.active_peer); }))
    {
        ::chat::contacts::PeerDirectoryItem row{};
        if (contacts.readPeer(out.active_peer, row).succeeded())
            out.nodes.insert(out.nodes.begin(), makeNodeInfoItem(row, contacts));
    }

    return out;
}

ChatNodeDetailSnapshot UConsoleChatWorkspaceModel::nodeDetails(
    ::chat::NodeId node_id) const
{
    ChatNodeDetailSnapshot out{};
    out.node_id = node_id;
    out.title = node_id == 0 ? "Node unavailable" : formatNodeLabel(node_id);

    if (node_id == 0)
    {
        out.subtitle = "No node id was attached to this action.";
        return out;
    }

    const auto* node = services_.contacts().getPeerByNodeId(node_id);
    if (node == nullptr)
    {
        out.subtitle = "No NodeInfo record is stored locally yet.";
        return out;
    }

    out.found = true;
    out.title = node->display_name.empty() ? formatNodeLabel(node->node_id)
                                           : node->display_name;
    out.subtitle = std::string(contactProtocolLabel(node->protocol)) + " / " +
                   (node->via_mqtt ? "MQTT" : "LoRa") + " / " +
                   formatAge(node->last_seen);
    if (::chat::contacts::observations::validReport(node->position))
    {
        out.has_position = true;
        out.lat = static_cast<double>(node->position.latitude_i) / 10000000.0;
        out.lon = static_cast<double>(node->position.longitude_i) / 10000000.0;

        const auto gps = ::platform::ui::gps::get_data();
        if (::communication::position::currentDevice(gps))
        {
            out.has_self_position = true;
            out.self_lat = gps.lat;
            out.self_lon = gps.lng;
        }
        if (out.has_self_position)
        {
            out.distance_m =
                distanceMeters(out.self_lat, out.self_lon, out.lat, out.lon);
            out.bearing_deg =
                bearingDegrees(out.self_lat, out.self_lon, out.lat, out.lon);
        }
    }

    ChatNodeDetailSection identity{"Identity", {}};
    appendDetailRow(identity, "Node ID", formatNodeInfoId(node->node_id));
    if (node->short_name[0] != '\0')
    {
        appendDetailRow(identity, "Short name", node->short_name);
    }
    if (node->long_name[0] != '\0')
    {
        appendDetailRow(identity, "Long name", node->long_name);
    }
    appendDetailRow(identity, "Protocol", contactProtocolLabel(node->protocol));
    appendDetailRow(identity, "Role", roleLabel(node->role));
    if (node->hw_model != 0)
    {
        appendDetailRow(identity,
                        "HW model",
                        "Meshtastic #" + std::to_string(node->hw_model));
    }
    appendDetailRow(identity,
                    "Channel",
                    node->channel == 0xFF
                        ? "Unknown"
                        : std::to_string(static_cast<unsigned>(node->channel)));
    appendDetailRow(identity, "Transport", node->via_mqtt ? "MQTT" : "LoRa");
    appendDetailRow(identity, "Contact", node->is_contact ? "Yes" : "No");
    appendDetailRow(identity,
                    "Ignored",
                    node->is_ignored ? "Yes" : "No",
                    node->is_ignored);
    appendDetailSection(out, std::move(identity));

    ChatNodeDetailSection radio{"Radio", {}};
    appendDetailRow(radio,
                    "RSSI",
                    std::isfinite(node->rssi)
                        ? formatFloatValue(node->rssi, " dBm", 0)
                        : "Unknown");
    appendDetailRow(radio,
                    "SNR",
                    std::isfinite(node->snr)
                        ? formatFloatValue(node->snr, " dB", 1)
                        : "Unknown");
    appendDetailRow(radio,
                    "Hops",
                    node->hops_away == 0xFF
                        ? "Unknown"
                        : std::to_string(static_cast<unsigned>(
                              node->hops_away)));
    if (node->next_hop != 0)
    {
        appendDetailRow(radio,
                        "Next hop",
                        std::to_string(static_cast<unsigned>(node->next_hop)));
    }
    appendDetailRow(radio, "Last seen", formatAge(node->last_seen));
    appendDetailSection(out, std::move(radio));

    ChatNodeDetailSection position{"Position", {}};
    if (out.has_position)
    {
        appendDetailRow(position,
                        "Latitude",
                        formatCoordinate(node->position.latitude_i));
        appendDetailRow(position,
                        "Longitude",
                        formatCoordinate(node->position.longitude_i));
        if (node->position.has_altitude)
        {
            appendDetailRow(position,
                            "Altitude",
                            std::to_string(node->position.altitude) + " m");
        }
        if (node->position.timestamp != 0)
        {
            appendDetailRow(position,
                            "Position age",
                            formatAge(node->position.timestamp));
        }
        if (node->position.precision_bits != 0)
        {
            appendDetailRow(position,
                            "Precision",
                            std::to_string(node->position.precision_bits) +
                                " bits");
        }
        if (node->position.gps_accuracy_mm != 0)
        {
            appendDetailRow(
                position,
                "GPS accuracy",
                formatFloatValue(
                    static_cast<double>(node->position.gps_accuracy_mm) /
                        1000.0,
                    " m",
                    1));
        }
        appendDetailRow(position, "PDOP", formatDop(node->position.pdop));
        appendDetailRow(position, "HDOP", formatDop(node->position.hdop));
        appendDetailRow(position, "VDOP", formatDop(node->position.vdop));
    }
    else
    {
        appendDetailRow(position,
                        "Stored position",
                        "No POSITION packet has been stored.",
                        true);
    }
    appendDetailSection(out, std::move(position));

    ChatNodeDetailSection security{"Security", {}};
    appendDetailRow(security,
                    "Public key",
                    node->has_public_key ? "Stored" : "Not stored",
                    !node->has_public_key);
    appendDetailRow(security,
                    "Key verification",
                    node->key_manually_verified ? "Trusted" : "Unverified",
                    node->has_public_key && !node->key_manually_verified);
    if (node->has_macaddr)
    {
        appendDetailRow(security, "MAC", formatMacAddress(node->macaddr));
    }
    appendDetailSection(out, std::move(security));

    ChatNodeDetailSection metrics{"Device metrics", {}};
    if (node->has_device_metrics)
    {
        const auto& m = node->device_metrics;
        if (m.has_battery_level)
        {
            appendDetailRow(metrics,
                            "Battery",
                            std::to_string(m.battery_level) + "%");
        }
        if (m.has_voltage)
        {
            appendDetailRow(metrics,
                            "Voltage",
                            formatFloatValue(m.voltage, " V", 2));
        }
        if (m.has_channel_utilization)
        {
            appendDetailRow(metrics,
                            "Channel util",
                            formatFloatValue(m.channel_utilization, "%", 1));
        }
        if (m.has_air_util_tx)
        {
            appendDetailRow(metrics,
                            "TX air util",
                            formatFloatValue(m.air_util_tx, "%", 1));
        }
        if (m.has_uptime_seconds)
        {
            appendDetailRow(metrics,
                            "Uptime",
                            std::to_string(m.uptime_seconds) + " s");
        }
    }
    else
    {
        appendDetailRow(metrics, "Telemetry", "No device metrics stored.");
    }
    appendDetailSection(out, std::move(metrics));

    return out;
}

bool UConsoleChatWorkspaceModel::selectConversationAt(
    std::size_t index,
    std::size_t conversation_limit,
    ChatThreadSortMode sort_mode)
{
    if (displayed_conversations_.empty())
    {
        static_cast<void>(snapshot(conversation_limit, 0, sort_mode));
    }
    return index < displayed_conversations_.size() && selectDisplayedConversation(displayed_conversations_[index]);
}

bool UConsoleChatWorkspaceModel::selectConversation(
    const ::chat::ConversationId& conversation)
{
    return selectDisplayedConversation(bindConversation(conversation));
}

ChatThreadSelection UConsoleChatWorkspaceModel::bindConversation(const ::chat::ConversationId& conversation) const
{
    if (conversation.protocol != services_.meshProtocol()) return {conversation};
    return ::chat::native::historySelection(conversation, services_.contacts(), active_conversation_, active_peer_);
}

bool UConsoleChatWorkspaceModel::selectDisplayedConversation(const ChatThreadSelection& selection)
{
    if (!::chat::native::open(selection, services_.meshProtocol(), services_.contacts(),
                              active_conversation_, active_peer_))
    {
        action_status_ = "Conversation or contact changed. Refresh the list.";
        return false;
    }
    active_initialized_ = true;
    last_read_sequence_ = 0;
    action_status_ = "Conversation selected.";
    return true;
}

bool UConsoleChatWorkspaceModel::acknowledgeVisible(const ChatWorkspaceSnapshot& page)
{
    const auto& peer = ::chat::native::recipientFor(active_conversation_, active_peer_);
    if (!active_initialized_ || !(page.active_conversation == active_conversation_) ||
        active_conversation_.protocol != services_.meshProtocol() ||
        page.active_peer.kind != peer.kind ||
        (peer.kind != ::chat::MeshPeerIdentityKind::None && !page.active_peer.samePeer(peer)))
        return false;
    if (!page.incoming.sequence) return true;
    if (page.incoming_row >= page.messages.size() || !(page.incoming.conversation == active_conversation_)) return false;
    if (page.incoming.sequence == last_read_sequence_) return true;
    if (!::chat::read::acknowledgeVisible(services_.chat(), active_conversation_, page.incoming, true)) return false;
    last_read_sequence_ = page.incoming.sequence;
    return true;
}

bool UConsoleChatWorkspaceModel::selectPrimaryConversation()
{
    return selectConversation(primaryConversation());
}

bool UConsoleChatWorkspaceModel::sendText(const std::string& text)
{
    ensureActiveConversation();
    const std::string trimmed = trimCopy(text);
    if (trimmed.empty())
    {
        action_status_ = "Type a message before sending.";
        return false;
    }
    if (!canSendActiveConversation())
    {
        const auto channel = ::chat::channels::checkTextTarget(active_conversation_, services_.config());
        if (channel == ::chat::channels::Status::MissingKey) action_status_ = "Channel key missing.";
        else if (channel == ::chat::channels::Status::Disabled) action_status_ = "Channel disabled.";
        else if (channel != ::chat::channels::Status::Ready || !currentRecipient() ||
                 !services_.chat().canSendToConversation(active_conversation_))
            action_status_ = "Conversation is read-only in the active protocol.";
        else action_status_ = "No Linux mesh transport is connected.";
        return false;
    }

    const auto result = ::chat::native::sendText(services_.chat(), services_.contacts(), services_.config(),
                                                 active_conversation_, ::chat::native::recipientFor(active_conversation_, active_peer_), trimmed);
    if (!result.ok || !result.msg_id)
    {
        action_status_ = "Message failed to queue.";
        return false;
    }

    action_status_ = "Message queued.";
    return true;
}

namespace
{
bool shareCurrent(linux_app::LinuxAppServices& services, const ::chat::ConversationId& target,
                  ::chat::position_actions::MessageKind kind, std::string& status)
{
    namespace actions = ::chat::position_actions;
    const bool poi = kind == actions::MessageKind::Waypoint;
    const auto gps = ::platform::ui::gps::get_data();
    actions::CurrentShare share{};
    const auto result = share.send(kind, target, services.config(), services.meshAdapter(), gps,
                                   sys::millis_now(), sys::epoch_seconds_now(),
                                   "Trail Mate POI", "Shared from uConsole current GPS fix");
    switch (result)
    {
    case actions::Status::Offline:
        status = "No Linux mesh transport is connected.";
        break;
    case actions::Status::Unsupported:
        status = poi ? "POI sharing is unavailable in this conversation." : "Position sharing is unavailable in this conversation.";
        break;
    case actions::Status::Restricted:
        status = "GPS or channel settings prevent sharing this location.";
        break;
    case actions::Status::NoFix:
        status = poi ? "No recent GPS fix to turn into a POI." : "No recent GPS fix to send.";
        break;
    case actions::Status::Queued:
        status = poi ? "POI queued." : "Position queued.";
        return true;
    case actions::Status::SendFailed:
        status = poi ? "POI failed to queue." : "Position failed to queue.";
        break;
    default:
        status = poi ? "POI encoding failed." : "Position encoding failed.";
        break;
    }
    return false;
}
} // namespace

bool UConsoleChatWorkspaceModel::sendCurrentPosition()
{
    ensureActiveConversation();
    if (!currentRecipient())
    {
        action_status_ = "Contact is unavailable.";
        return false;
    }
    return shareCurrent(services_, active_conversation_, ::chat::position_actions::MessageKind::PositionReport, action_status_);
}

bool UConsoleChatWorkspaceModel::sendCurrentPoi()
{
    ensureActiveConversation();
    if (!currentRecipient())
    {
        action_status_ = "Contact is unavailable.";
        return false;
    }
    return shareCurrent(services_, active_conversation_, ::chat::position_actions::MessageKind::Waypoint, action_status_);
}

bool UConsoleChatWorkspaceModel::selectNodeConversation(::chat::NodeId node_id)
{
    ::chat::contacts::PeerBrowseEntry peer;
    return !::chat::infra::isReticulumMeshProtocol(services_.meshProtocol()) &&
           services_.contacts().findEntry(node_id, peer) && selectNodeConversation(peer);
}

bool UConsoleChatWorkspaceModel::selectNodeConversation(const ::chat::contacts::PeerBrowseEntry& peer)
{
    ::chat::ConversationId target;
    if (!::chat::contacts::resolvePeerChat(services_.contacts(), peer, services_.meshProtocol(), target))
    {
        action_status_ = "Select a complete address in the active protocol.";
        return false;
    }
    return selectDisplayedConversation({target, peer});
}

void UConsoleChatWorkspaceModel::ensureActiveConversation()
{
    if (active_initialized_) return;
    active_conversation_ = primaryConversation();
    active_initialized_ = true;
}

::chat::ConversationId UConsoleChatWorkspaceModel::primaryConversation() const
{
    return ::chat::ConversationId(::chat::ChannelId::PRIMARY, 0,
                                  services_.meshProtocol());
}

bool UConsoleChatWorkspaceModel::currentRecipient() const
{
    return active_conversation_.protocol == services_.meshProtocol() &&
           ::chat::native::currentRecipient(active_conversation_, ::chat::native::recipientFor(active_conversation_, active_peer_),
                                            services_.contacts());
}

bool UConsoleChatWorkspaceModel::canSendActiveConversation() const
{
    if (!::chat::native::canSend(services_.chat(), services_.contacts(), services_.config(),
                                 active_conversation_, ::chat::native::recipientFor(active_conversation_, active_peer_)))
    {
        return false;
    }

    return ::chat::native::supportsTextTarget(services_.meshAdapter(), active_conversation_);
}

std::vector<::chat::ConversationMeta>
UConsoleChatWorkspaceModel::loadConversationPage(std::size_t limit,
                                                 std::size_t* total,
                                                 ChatThreadSortMode sort_mode,
                                                 std::vector<ChatNodeInfoItem>* nodes) const
{
    const std::size_t fetch_limit = std::max<std::size_t>(limit, 64U);
    std::size_t stored_total = 0;
    auto conversations = services_.chat().getConversations(0,
                                                           fetch_limit,
                                                           &stored_total);
    auto& contacts = services_.contacts();
    const auto contact_nodes = contacts.getContacts();
    const auto nearby_nodes = contacts.getNearby();
    const auto active = services_.meshProtocol();
    const std::size_t before_node_conversations = conversations.size();
    for (const auto& node : contact_nodes)
    {
        if (nodes && nodes->size() < limit) nodes->push_back(makeNodeInfoItem(node, contacts));
        appendNodeConversationIfMissing(conversations, node, active);
    }
    for (const auto& node : nearby_nodes)
    {
        if (nodes && nodes->size() < limit) nodes->push_back(makeNodeInfoItem(node, contacts));
        appendNodeConversationIfMissing(conversations, node, active);
    }
    if (total != nullptr)
    {
        *total =
            stored_total + (conversations.size() - before_node_conversations);
    }
    const auto gps = ::platform::ui::gps::get_data();
    sortConversations(conversations,
                      sort_mode,
                      contacts,
                      gps.valid,
                      gps.lat,
                      gps.lng);
    if (conversations.size() > limit)
    {
        conversations.resize(limit);
    }
    return conversations;
}

} // namespace trailmate::uconsole
