#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "chat/usecase/native_conversation.h"
#include "chat/usecase/visible_history.h"

namespace trailmate::linux_app
{
class LinuxAppServices;
}

namespace trailmate::uconsole
{

enum class ChatThreadSortMode
{
    Recent,
    Hops,
    Distance,
    LastSeen,
};

using ChatThreadSelection = ::chat::native::Selection;

struct ChatConversationItem : ChatThreadSelection
{
    std::string group{};
    std::string title{};
    std::string preview{};
    std::string meta{};
    std::string facts{};
    std::string unread_source{};
    std::uint32_t last_seen = 0;
    std::uint8_t hops_away = 0xFF;
    double distance_m = 0.0;
    int unread = 0;
    bool has_distance = false;
    bool direct = false;
    bool contact = false;
    bool broadcast = false;
    bool team = false;
    bool active = false;
};

struct ChatMessageItem
{
    std::string sender{};
    std::string text{};
    std::string meta{};
    bool outgoing = false;
    bool failed = false;
};

struct ChatNodeInfoItem
{
    ::chat::NodeId node_id = 0;
    ::chat::contacts::PeerBrowseEntry peer{};
    bool can_message = false;
    std::string title{};
    std::string subtitle{};
    std::string signal{};
    std::string position{};
    std::string status{};
    bool via_mqtt = false;
    bool has_position = false;
    bool is_contact = false;
    bool is_ignored = false;
    bool has_public_key = false;
    bool key_verified = false;
};

struct ChatNodeDetailRow
{
    std::string label{};
    std::string value{};
    bool attention = false;
};

struct ChatNodeDetailSection
{
    std::string title{};
    std::vector<ChatNodeDetailRow> rows{};
};

struct ChatNodeDetailSnapshot
{
    bool found = false;
    ::chat::NodeId node_id = 0;
    std::string title{};
    std::string subtitle{};
    bool has_position = false;
    double lat = 0.0;
    double lon = 0.0;
    bool has_self_position = false;
    double self_lat = 0.0;
    double self_lon = 0.0;
    double distance_m = 0.0;
    double bearing_deg = 0.0;
    std::vector<ChatNodeDetailSection> sections{};
};

struct ChatWorkspaceSnapshot
{
    std::vector<ChatConversationItem> conversations{};
    std::vector<ChatMessageItem> messages{};
    std::vector<ChatNodeInfoItem> nodes{};
    ::chat::ConversationId active_conversation{};
    ::chat::contacts::PeerBrowseEntry active_peer{};
    ::chat::read::VisibleIncoming incoming{};
    std::size_t incoming_row = 0;
    std::string active_title{};
    std::string active_meta{};
    std::string action_status{};
    std::size_t total_conversations = 0;
    int total_unread = 0;
    bool can_send = true;
    bool can_send_position = false;
    bool can_send_poi = false;
};

class UConsoleChatWorkspaceModel final
{
  public:
    explicit UConsoleChatWorkspaceModel(linux_app::LinuxAppServices& services);

    [[nodiscard]] ChatWorkspaceSnapshot snapshot(std::size_t conversation_limit,
                                                 std::size_t message_limit,
                                                 ChatThreadSortMode sort_mode =
                                                     ChatThreadSortMode::Recent);

    bool selectConversationAt(std::size_t index,
                              std::size_t conversation_limit,
                              ChatThreadSortMode sort_mode =
                                  ChatThreadSortMode::Recent);
    bool selectConversation(const ::chat::ConversationId& conversation);
    [[nodiscard]] ChatThreadSelection bindConversation(const ::chat::ConversationId& conversation) const;
    bool selectDisplayedConversation(const ChatThreadSelection& selection);
    bool acknowledgeVisible(const ChatWorkspaceSnapshot& page);
    bool selectPrimaryConversation();
    bool sendText(const std::string& text);
    bool sendCurrentPosition();
    bool sendCurrentPoi();
    bool selectNodeConversation(::chat::NodeId node_id);
    bool selectNodeConversation(const ::chat::contacts::PeerBrowseEntry& peer);
    [[nodiscard]] ChatNodeDetailSnapshot nodeDetails(::chat::NodeId node_id) const;

    [[nodiscard]] const ::chat::ConversationId& activeConversation() const
    {
        return active_conversation_;
    }

  private:
    void ensureActiveConversation();
    [[nodiscard]] ::chat::ConversationId primaryConversation() const;
    [[nodiscard]] bool canSendActiveConversation() const;
    [[nodiscard]] bool currentRecipient() const;
    [[nodiscard]] std::vector<::chat::ConversationMeta> loadConversationPage(
        std::size_t limit,
        std::size_t* total,
        ChatThreadSortMode sort_mode,
        std::vector<ChatNodeInfoItem>* nodes = nullptr) const;

    linux_app::LinuxAppServices& services_;
    ::chat::ConversationId active_conversation_{};
    ::chat::contacts::PeerBrowseEntry active_peer_{};
    std::uint64_t last_read_sequence_ = 0;
    std::vector<ChatThreadSelection> displayed_conversations_{};
    std::string action_status_{};
    bool active_initialized_ = false;
};

} // namespace trailmate::uconsole
