/**
 * @file ram_store.h
 * @brief RAM-based chat storage
 */

#pragma once

#include "chat/domain/chat_types.h"
#include "chat/ports/i_chat_store.h"
#include <map>
#include <vector>

namespace chat
{

/**
 * @brief RAM-based chat storage
 * Uses ring buffers for message storage
 */
class RamStore : public IChatStore
{
  public:
    static constexpr size_t MAX_MESSAGES_TOTAL = 20;

    RamStore();
    virtual ~RamStore();

    void append(const ChatMessage& msg) override;
    std::vector<ChatMessage> loadRecent(const ConversationId& conv, size_t n) override;
    std::vector<ChatMessage> loadPageFromLatest(const ConversationId& conv,
                                                size_t offset_from_latest,
                                                size_t limit,
                                                size_t* total) override;
    std::vector<ConversationMeta> loadConversationPage(size_t offset,
                                                       size_t limit,
                                                       size_t* total) override;
    bool readStoredConversation(MeshProtocol owner, size_t index, read::StoredConversation& out, size_t& total) override;
    bool markReadThrough(const ConversationId& conv, uint64_t sequence, int& remaining) override;
    int getUnread(const ConversationId& conv) const override;
    void clearConversation(const ConversationId& conv) override;
    void clearAll() override;
    bool updateMessageStatus(MessageId msg_id, MessageStatus status) override;
    bool updateMessageStatusForProtocol(MessageId msg_id,
                                        MeshProtocol protocol,
                                        MessageStatus status) override;
    bool getMessage(MessageId msg_id, ChatMessage* out) const override;
    bool getMessageForProtocol(MessageId msg_id,
                               MeshProtocol protocol,
                               ChatMessage* out) const override;
    bool hasReticulumLxmfMessageHash(const uint8_t* lxmf_hash) const override;

  private:
    struct ConversationStorage
    {
        std::vector<ChatMessage> messages;
        int unread_count;

        ConversationStorage() : unread_count(0) {}
    };

    std::map<ConversationId, ConversationStorage> conversations_;
    uint64_t next_sequence_ = 1;
    size_t total_message_count_ = 0;

    ConversationStorage& getConversationStorage(const ConversationId& conv);
    const ConversationStorage& getConversationStorage(const ConversationId& conv) const;
    void evictOldestMessage();
};

} // namespace chat
