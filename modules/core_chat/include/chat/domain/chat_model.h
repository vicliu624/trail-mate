/**
 * @file chat_model.h
 * @brief Chat domain model
 */

#pragma once

#include "chat/domain/chat_policy.h"
#include "chat/domain/chat_types.h"
#include <map>
#include <string>
#include <vector>

namespace chat
{

/**
 * @brief Chat domain model
 * Manages chat state: messages, unread counts, channels
 */
class ChatModel
{
  public:
    static constexpr size_t MAX_MESSAGES_TOTAL = 20;
    static constexpr size_t MAX_FAILED_MESSAGES = 5;

    ChatModel();
    ~ChatModel();

    void onIncoming(const ChatMessage& msg);
    void onSendQueued(const ChatMessage& msg);
    bool updateMessageStatus(MessageId msg_id, MessageStatus status);
    bool updateMessageStatusForProtocol(MessageId msg_id,
                                        MeshProtocol protocol,
                                        MessageStatus status);

    /**
     * @brief Handle send result
     * @param msg_id Message ID
     * @param ok true if sent successfully
     */
    void onSendResult(MessageId msg_id, bool ok);

    int getUnread(const ConversationId& conv) const;
    void reconcileUnread(const ConversationId& conv, int remaining);
    std::vector<ChatMessage> getRecent(const ConversationId& conv, size_t limit) const;

    /**
     * @brief Get conversation list metadata (sorted by last_timestamp desc)
     */
    std::vector<ConversationMeta> getConversations() const;

    /**
     * @brief Get failed messages
     */
    std::vector<ChatMessage> getFailedMessages() const;

    /**
     * @brief Get message by ID
     */
    const ChatMessage* getMessage(MessageId msg_id) const;
    const ChatMessage* getMessageForProtocol(MessageId msg_id,
                                             MeshProtocol protocol) const;

    /**
     * @brief Clear all conversations and failed messages
     */
    void clearAll();

    /**
     * @brief Clear one conversation and matching failed-message entries
     */
    void clearConversation(const ConversationId& conv);

    /**
     * @brief Set policy
     */
    void setPolicy(const ChatPolicy& policy)
    {
        policy_ = policy;
    }

    /**
     * @brief Get current policy
     */
    const ChatPolicy& getPolicy() const
    {
        return policy_;
    }

  private:
    struct StoredMessageEntry
    {
        ChatMessage message;
        uint32_t sequence = 0;
    };

    struct ConversationData
    {
        std::vector<StoredMessageEntry> messages;
        int unread_count;
        uint32_t last_ts;
        std::string preview;
        bool muted;

        ConversationData() : unread_count(0), last_ts(0), muted(false) {}
    };

    std::map<ConversationId, ConversationData> conversations_;
    std::vector<ChatMessage> failed_messages_;
    ChatPolicy policy_;
    MessageId next_msg_id_;
    uint32_t next_sequence_ = 1;
    size_t total_message_count_ = 0;

    ConversationData& getConvData(const ConversationId& conv);
    const ConversationData& getConvData(const ConversationId& conv) const;
    void appendMessage(const ConversationId& conv, const ChatMessage& msg);
    void evictOldestMessage();
    static void refreshConversationMeta(ConversationData& data);
};

} // namespace chat
