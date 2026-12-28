/**
 * @file ram_store.cpp
 * @brief RAM-based chat storage implementation
 */

#include "chat/infra/store/ram_store.h"
#include "chat/domain/conversation_name.h"
#include "chat/read/visible_suffix.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <tuple>
#include <utility>

namespace chat
{

RamStore::RamStore()
{
}

RamStore::~RamStore()
{
}

void RamStore::append(const ChatMessage& msg)
{
    if (total_message_count_ >= MAX_MESSAGES_TOTAL)
    {
        evictOldestMessage();
    }

    ConversationId conv = conversationIdForMessage(msg);
    ConversationStorage& storage = getConversationStorage(conv);
    storage.messages.push_back(msg);
    storage.messages.back().store_sequence = next_sequence_++;
    total_message_count_++;
    if (msg.status == MessageStatus::Incoming)
    {
        storage.unread_count++;
    }
}

std::vector<ChatMessage> RamStore::loadRecent(const ConversationId& conv, size_t n)
{
    return loadPageFromLatest(conv, 0, n, nullptr);
}

std::vector<ChatMessage> RamStore::loadPageFromLatest(const ConversationId& conv,
                                                      size_t offset_from_latest,
                                                      size_t limit,
                                                      size_t* total)
{
    const ConversationStorage& storage = std::as_const(*this).getConversationStorage(conv);
    std::vector<ChatMessage> result;

    size_t count = storage.messages.size();
    if (total)
    {
        *total = count;
    }
    if (limit == 0 || offset_from_latest >= count)
    {
        return result;
    }

    const size_t available = count - offset_from_latest;
    const size_t to_read = std::min<size_t>(limit, available);
    size_t start = count - offset_from_latest - to_read;
    const size_t end = start + to_read;

    for (size_t i = start; i < end; i++)
    {
        result.push_back(storage.messages[i]);
    }

    return result;
}

bool RamStore::readStoredConversation(MeshProtocol owner, size_t index, read::StoredConversation& out, size_t& total)
{
    return read::selectStoredConversation(
        conversations_, index, out, total,
        [owner](const auto& pair, uint32_t& timestamp)
        {
            if (pair.first.protocol != owner || pair.second.messages.empty()) return false;
            timestamp = pair.second.messages.back().timestamp;
            return true;
        },
        [](const auto& pair, read::StoredConversation& row)
        {
            row.id = pair.first;
            row.unread = static_cast<uint32_t>(pair.second.unread_count);
            row.message_count = pair.second.messages.size();
            row.latest_sequence = pair.second.messages.back().store_sequence;
        });
}

std::vector<ConversationMeta> RamStore::loadConversationPage(size_t offset,
                                                             size_t limit,
                                                             size_t* total)
{
    std::vector<ConversationMeta> list;
    list.reserve(conversations_.size());
    for (const auto& pair : conversations_)
    {
        const ConversationId& conv = pair.first;
        const ConversationStorage& storage = pair.second;
        size_t count = storage.messages.size();
        if (count == 0)
        {
            continue;
        }
        const ChatMessage& latest = storage.messages.back();
        ConversationMeta meta;
        meta.id = conv;
        meta.preview = latest.text;
        meta.last_timestamp = latest.timestamp;
        meta.unread = storage.unread_count;
        meta.reticulum_identity = latest.reticulum_identity;
        meta.name = fallbackConversationName(conv);
        list.push_back(meta);
    }

    std::sort(list.begin(), list.end(),
              [](const ConversationMeta& a, const ConversationMeta& b)
              {
                  return a.last_timestamp > b.last_timestamp;
              });
    if (total)
    {
        *total = list.size();
    }
    if (limit != 0 && offset < list.size())
    {
        size_t end = offset + limit;
        if (end > list.size())
        {
            end = list.size();
        }
        return std::vector<ConversationMeta>(list.begin() + static_cast<long>(offset),
                                             list.begin() + static_cast<long>(end));
    }
    if (offset >= list.size())
    {
        return {};
    }
    if (offset > 0)
    {
        return std::vector<ConversationMeta>(list.begin() + static_cast<long>(offset), list.end());
    }
    return list;
}

bool RamStore::markReadThrough(const ConversationId& conv, uint64_t sequence, int& remaining)
{
    const auto it = conversations_.find(conv);
    if (it == conversations_.end()) return false;
    auto& data = it->second;
    if (!read::unreadAfter(data.messages, data.unread_count, sequence, remaining)) return false;
    data.unread_count = remaining;
    return true;
}

int RamStore::getUnread(const ConversationId& conv) const
{
    const ConversationStorage& storage = getConversationStorage(conv);
    return storage.unread_count;
}

void RamStore::clearConversation(const ConversationId& conv)
{
    ConversationStorage& storage = getConversationStorage(conv);
    total_message_count_ -= std::min(total_message_count_, storage.messages.size());
    storage.messages.clear();
    storage.unread_count = 0;
    conversations_.erase(conv);
}

void RamStore::clearAll()
{
    conversations_.clear();
    total_message_count_ = 0;
}

bool RamStore::updateMessageStatus(MessageId msg_id, MessageStatus status)
{
    if (msg_id == 0) return false;
    for (auto& pair : conversations_)
    {
        ConversationStorage& storage = pair.second;
        size_t count = storage.messages.size();
        for (size_t i = 0; i < count; ++i)
        {
            ChatMessage* msg = &storage.messages[i];
            if (!msg) continue;
            if (msg->msg_id != msg_id) continue;
            if (msg->from != 0) continue; // only update outgoing messages
            msg->status = status;
            return true;
        }
    }
    return false;
}

bool RamStore::updateMessageStatusForProtocol(MessageId msg_id,
                                              MeshProtocol protocol,
                                              MessageStatus status)
{
    if (msg_id == 0) return false;
    for (auto& pair : conversations_)
    {
        ConversationStorage& storage = pair.second;
        size_t count = storage.messages.size();
        for (size_t i = 0; i < count; ++i)
        {
            ChatMessage* msg = &storage.messages[i];
            if (!msg) continue;
            if (msg->msg_id != msg_id || msg->protocol != protocol) continue;
            if (msg->from != 0) continue; // only update outgoing messages
            msg->status = status;
            return true;
        }
    }
    return false;
}

bool RamStore::getMessage(MessageId msg_id, ChatMessage* out) const
{
    if (msg_id == 0)
    {
        return false;
    }

    for (const auto& pair : conversations_)
    {
        const ConversationStorage& storage = pair.second;
        for (const auto& entry : storage.messages)
        {
            if (entry.msg_id != msg_id)
            {
                continue;
            }
            if (out)
            {
                *out = entry;
            }
            return true;
        }
    }
    return false;
}

bool RamStore::getMessageForProtocol(MessageId msg_id,
                                     MeshProtocol protocol,
                                     ChatMessage* out) const
{
    if (msg_id == 0)
    {
        return false;
    }

    for (const auto& pair : conversations_)
    {
        const ConversationStorage& storage = pair.second;
        for (const auto& entry : storage.messages)
        {
            if (entry.msg_id != msg_id ||
                entry.protocol != protocol)
            {
                continue;
            }
            if (out)
            {
                *out = entry;
            }
            return true;
        }
    }
    return false;
}

bool RamStore::hasReticulumLxmfMessageHash(const uint8_t* lxmf_hash) const
{
    if (!lxmf_hash || isAllZeroKeyBytes(lxmf_hash, kReticulumLxmfHashSize))
    {
        return false;
    }

    for (const auto& pair : conversations_)
    {
        const ConversationStorage& storage = pair.second;
        for (const auto& entry : storage.messages)
        {
            const ChatMessage& message = entry;
            if (!chat::hasReticulumLxmfMessageHash(message))
            {
                continue;
            }
            if (std::memcmp(message.reticulum_lxmf_hash,
                            lxmf_hash,
                            kReticulumLxmfHashSize) == 0)
            {
                return true;
            }
        }
    }
    return false;
}

void RamStore::evictOldestMessage()
{
    auto oldest_it = conversations_.end();
    size_t oldest_index = 0;
    uint64_t oldest_sequence = 0;
    bool found = false;

    for (auto it = conversations_.begin(); it != conversations_.end(); ++it)
    {
        auto& messages = it->second.messages;
        for (size_t index = 0; index < messages.size(); ++index)
        {
            if (!found || messages[index].store_sequence < oldest_sequence)
            {
                oldest_it = it;
                oldest_index = index;
                oldest_sequence = messages[index].store_sequence;
                found = true;
            }
        }
    }

    if (!found)
    {
        total_message_count_ = 0;
        return;
    }

    ConversationStorage& storage = oldest_it->second;
    const auto removed = storage.messages[oldest_index].status;
    storage.messages.erase(storage.messages.begin() + static_cast<long>(oldest_index));
    if (removed == MessageStatus::Incoming && storage.unread_count > 0)
    {
        const auto retained = std::count_if(storage.messages.begin(), storage.messages.end(),
                                            [](const auto& entry)
                                            { return entry.status == MessageStatus::Incoming; });
        storage.unread_count = std::min(storage.unread_count, static_cast<int>(retained));
    }
    if (storage.messages.empty())
    {
        conversations_.erase(oldest_it);
    }
    if (total_message_count_ > 0)
    {
        total_message_count_--;
    }
}

RamStore::ConversationStorage& RamStore::getConversationStorage(const ConversationId& conv)
{
    auto it = conversations_.find(conv);
    if (it == conversations_.end())
    {
        auto result = conversations_.emplace(std::piecewise_construct,
                                             std::forward_as_tuple(conv),
                                             std::forward_as_tuple());
        return result.first->second;
    }
    return it->second;
}

const RamStore::ConversationStorage& RamStore::getConversationStorage(const ConversationId& conv) const
{
    auto it = conversations_.find(conv);
    if (it == conversations_.end())
    {
        static ConversationStorage empty;
        return empty;
    }
    return it->second;
}

} // namespace chat
