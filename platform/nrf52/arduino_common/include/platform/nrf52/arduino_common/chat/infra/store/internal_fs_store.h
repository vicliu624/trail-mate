#pragma once

#include "chat/ports/i_chat_store.h"

#include <map>
#include <vector>

namespace platform::nrf52::arduino_common::chat::infra::store
{

class InternalFsStore final : public ::chat::IChatStore
{
  public:
    static constexpr size_t kMaxMessagesTotal = 20;

    explicit InternalFsStore(const char* path = "/chat_messages.bin");
    ~InternalFsStore() override = default;

    bool isReady() const override { return ready_; }
    ::chat::ChatStorePersistence persistenceCapability() const override { return ::chat::ChatStorePersistence::Persistent; }
    void append(const ::chat::ChatMessage& msg) override;
    bool appendDurably(const ::chat::ChatMessage& msg) override;
    std::vector<::chat::ChatMessage> loadRecent(const ::chat::ConversationId& conv, size_t n) override;
    std::vector<::chat::ChatMessage> loadPageFromLatest(const ::chat::ConversationId& conv,
                                                        size_t offset_from_latest,
                                                        size_t limit,
                                                        size_t* total) override;
    std::vector<::chat::ConversationMeta> loadConversationPage(size_t offset,
                                                               size_t limit,
                                                               size_t* total) override;
    bool markReadThrough(const ::chat::ConversationId& conv, uint64_t sequence, int& remaining) override;
    int getUnread(const ::chat::ConversationId& conv) const override;
    void clearConversation(const ::chat::ConversationId& conv) override;
    bool tryClearConversation(const ::chat::ConversationId& conv) override;
    void clearAll() override;
    bool updateMessageStatus(::chat::MessageId msg_id, ::chat::MessageStatus status) override;
    bool updateMessageStatusForProtocol(::chat::MessageId msg_id,
                                        ::chat::MeshProtocol protocol,
                                        ::chat::MessageStatus status) override;
    bool getMessage(::chat::MessageId msg_id, ::chat::ChatMessage* out) const override;
    bool getMessageForProtocol(::chat::MessageId msg_id,
                               ::chat::MeshProtocol protocol,
                               ::chat::ChatMessage* out) const override;
    void flush() override;

  private:
    struct ConversationStorage
    {
        std::vector<::chat::ChatMessage> messages;
        int unread_count = 0;
    };

    struct FileHeader
    {
        uint32_t magic = 0;
        uint16_t version = 0;
        uint16_t conversation_count = 0;
        uint32_t next_sequence = 1;
    } __attribute__((packed));

    struct ConversationRecordV2
    {
        uint8_t protocol = 0;
        uint8_t channel = 0;
        uint16_t reserved = 0;
        uint32_t peer = 0;
        int32_t unread_count = 0;
        uint16_t message_count = 0;
        uint16_t reserved2 = 0;
    } __attribute__((packed));

    struct ConversationRecord
    {
        uint8_t protocol = 0;
        uint8_t channel = 0;
        uint16_t flags = 0;
        uint32_t peer = 0;
        int32_t unread_count = 0;
        uint16_t message_count = 0;
        uint16_t reserved2 = 0;
        uint8_t reticulum_destination_hash[::chat::kReticulumPeerHashSize] = {};
        uint8_t reticulum_identity_hash[::chat::kReticulumPeerHashSize] = {};
    } __attribute__((packed));

    struct MessageRecordV2
    {
        uint8_t protocol = 0;
        uint8_t channel = 0;
        uint8_t status = 0;
        uint8_t flags = 0;
        uint32_t from = 0;
        uint32_t peer = 0;
        uint32_t msg_id = 0;
        uint32_t timestamp = 0;
        uint32_t sequence = 0;
        uint8_t team_location_icon = 0;
        int32_t geo_lat_e7 = 0;
        int32_t geo_lon_e7 = 0;
        uint16_t text_len = 0;
        char text[220] = {};
    } __attribute__((packed));

    struct MessageRecordV3
    {
        uint8_t protocol = 0;
        uint8_t channel = 0;
        uint8_t status = 0;
        uint8_t flags = 0;
        uint32_t from = 0;
        uint32_t peer = 0;
        uint32_t msg_id = 0;
        uint32_t timestamp = 0;
        uint32_t sequence = 0;
        uint8_t team_location_icon = 0;
        int32_t geo_lat_e7 = 0;
        int32_t geo_lon_e7 = 0;
        uint16_t text_len = 0;
        uint8_t reticulum_destination_hash[::chat::kReticulumPeerHashSize] = {};
        uint8_t reticulum_identity_hash[::chat::kReticulumPeerHashSize] = {};
        char text[220] = {};
    } __attribute__((packed));

    struct MessageRecord
    {
        uint8_t protocol = 0;
        uint8_t channel = 0;
        uint8_t status = 0;
        uint8_t flags = 0;
        uint8_t rx_origin = 0;
        uint32_t from = 0;
        uint32_t peer = 0;
        uint32_t msg_id = 0;
        uint32_t timestamp = 0;
        uint32_t sequence = 0;
        uint8_t team_location_icon = 0;
        int32_t geo_lat_e7 = 0;
        int32_t geo_lon_e7 = 0;
        uint16_t text_len = 0;
        uint8_t reticulum_destination_hash[::chat::kReticulumPeerHashSize] = {};
        uint8_t reticulum_identity_hash[::chat::kReticulumPeerHashSize] = {};
        char text[220] = {};
    } __attribute__((packed));

    static constexpr uint32_t kMagic = 0x54534D43; // CMST
    static constexpr uint16_t kLegacyVersion = 2;
    static constexpr uint16_t kReticulumIdentityVersion = 3;
    static constexpr uint16_t kVersion = 4;

    bool ensureFs() const;
    bool loadFromFs();
    bool saveToFs() const;
    void markDirty();
    void maybeSave(bool force = false);
    void evictOldestMessage();
    ConversationStorage& getConversationStorage(const ::chat::ConversationId& conv);
    const ConversationStorage& getConversationStorage(const ::chat::ConversationId& conv) const;

    const char* path_ = nullptr;
    bool ready_ = false;
    std::map<::chat::ConversationId, ConversationStorage> conversations_;
    uint32_t next_sequence_ = 1;
    size_t total_message_count_ = 0;
    mutable uint32_t last_save_ms_ = 0;
    mutable uint32_t dirty_since_ms_ = 0;
    mutable size_t pending_write_count_ = 0;
    mutable bool dirty_ = false;

    static constexpr uint32_t kSaveIntervalMs = 1500;
    static constexpr size_t kMaxPendingWrites = 4;
};

} // namespace platform::nrf52::arduino_common::chat::infra::store
