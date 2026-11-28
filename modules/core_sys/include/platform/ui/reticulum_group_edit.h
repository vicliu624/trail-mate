#pragma once

#include "app/app_config_edit.h"
#include "chat/domain/reticulum_group_name.h"
#include "platform/ui/reticulum_group_keys.h"

#include <array>
#include <atomic>
#include <cstring>
#include <memory>
#include <new>

namespace platform::ui::reticulum_group_edits
{
enum class Result : uint8_t
{
    Ok,
    Busy,
    Invalid,
    StorageError,
    Uncertain,
};

inline bool idle()
{
    return reticulum_group_keys::detail::journalIdle();
}

// Configuration replacement/reset and GROUP mutations share this non-blocking
// admission boundary. The platform's restart/reset flag is checked again by
// the config owner after acquiring it, before preparing any secret journal.
inline std::atomic_flag& mutationFlag()
{
    static std::atomic_flag flag = ATOMIC_FLAG_INIT;
    return flag;
}

inline bool tryBeginMutation()
{
    return !mutationFlag().test_and_set(std::memory_order_acquire);
}

inline void endMutation()
{
    mutationFlag().clear(std::memory_order_release);
}

class MutationLease
{
  public:
    MutationLease() : owned_(tryBeginMutation()) {}
    ~MutationLease()
    {
        if (owned_) endMutation();
    }
    explicit operator bool() const { return owned_; }
    MutationLease(const MutationLease&) = delete;
    MutationLease& operator=(const MutationLease&) = delete;

  private:
    bool owned_;
};

// One edit at a time, under the existing config-owner lock (or Linux UI thread).
// The journal is private secret storage, never an alternative TMS metadata owner.
// Its allocation exists only during an edit/recovery, not on the ESP task stack.
class GroupEditJournal
{
  public:
    using Group = chat::ReticulumGroupDestinationConfig;
    using Secret = reticulum_group_keys::Secret;
    using PersistFn = app::AppConfigEdit::PersistFn;

    // Startup loads the SD metadata before the existing recovery owner runs.
    // Attest only its exact before/after metadata; unrelated imports never use
    // this exception. The caller owns MutationLease throughout the load.
    static bool importRecoveryDestination(const app::AppConfig& config, uint8_t destination[16])
    {
        std::unique_ptr<GroupEditJournal> journal(new (std::nothrow) GroupEditJournal);
        if (!journal || !journal->read()) return false;
        const auto& group = config.reticulumConfig().reticulum_groups[journal->bytes_[5]];
        if (!journal->groupMatches(group, false) && !journal->groupMatches(group, true)) return false;
        Secret current;
        const auto result = reticulum_group_keys::detail::loadStored(journal->bytes_.data() + 8, current);
        if (result != reticulum_group_keys::Result::Ok && result != reticulum_group_keys::Result::Missing) return false;
        if (!journal->keyMatches(current, false) && !journal->keyMatches(current, true)) return false;
        std::memcpy(destination, journal->bytes_.data() + 8, 16);
        return true;
    }

    ~GroupEditJournal()
    {
        reticulum_group_keys::wipe(bytes_.data(), bytes_.size());
    }

    static bool recover(app::AppConfig& config, void* context, PersistFn persist)
    {
        if (idle()) return true;
        MutationLease lease;
        if (!lease) return false;
        std::unique_ptr<GroupEditJournal> journal(new (std::nothrow) GroupEditJournal);
        if (!journal || !journal->read()) return false;
        return journal->finishRecovery(config, context, persist);
    }

    static Result commit(app::AppConfigEdit& edit, std::size_t slot,
                         const Group& desired, const Secret* key)
    {
        if (!edit.supportsPersistence() || slot >= reticulum_group_keys::kSlots) return Result::Invalid;
        MutationLease lease;
        if (!lease || !edit.persist(app::AppConfigChangeSet::none())) return Result::Busy;
        if (!idle()) return Result::Busy;
        std::unique_ptr<GroupEditJournal> journal(new (std::nothrow) GroupEditJournal);
        if (!journal) return Result::StorageError;
        auto& group = edit.config().reticulumConfig().reticulum_groups[slot];
        if (!journal->prepare(slot, group, desired, key)) return Result::Invalid;
        // An ambiguous preparation write must never invoke either business
        // mutation. Startup can safely abort a preparation that did persist.
        if (!journal->write(Phase::Prepared)) return Result::Uncertain;
        if (!journal->applyKey(true))
            return journal->abort(edit) ? Result::StorageError : Result::Uncertain;
        journal->project(group, true);
        if (!edit.persist(app::AppConfigChangeSet::mesh()))
            return journal->abort(edit) ? Result::StorageError : Result::Uncertain;
        // Both owners are durable before this decision. A failed marker write
        // is ambiguous: leave it for recovery, never guess that it aborted.
        if (!journal->write(Phase::Committed)) return Result::Uncertain;
        return journal->remove() ? Result::Ok : Result::Uncertain;
    }

  private:
    enum class Phase : uint8_t
    {
        Prepared = 1,
        Aborted = 2,
        Committed = 3
    };
    static constexpr std::size_t kSize = 224;
    static_assert(chat::kReticulumGroupNameMaxLen == 32, "Journal metadata uses fixed-width names");
    static_assert(chat::kReticulumGroupDestinationMaxCount == reticulum_group_keys::kSlots,
                  "Group metadata and key capacities must agree");
    static constexpr std::size_t kBeforeMeta = 24;
    static constexpr std::size_t kAfterMeta = 58;
    static constexpr std::size_t kBeforeKey = 92;
    static constexpr std::size_t kAfterKey = 156;
    std::array<uint8_t, kSize> bytes_{};

    static uint32_t checksum(const uint8_t* data, std::size_t size)
    {
        uint32_t crc = 0xffffffffU;
        for (std::size_t index = 0; index < size; ++index)
        {
            crc ^= data[index];
            for (unsigned bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
        }
        return ~crc;
    }

    bool read()
    {
        std::size_t size = 0;
        if (settings_store::read_blob_into(reticulum_group_keys::detail::kNamespace,
                                           reticulum_group_keys::detail::kJournalKey,
                                           bytes_.data(), bytes_.size(), &size) !=
                settings_store::BlobReadResult::Ok ||
            size != kSize ||
            std::memcmp(bytes_.data(), "RGJ1", 4) || bytes_[4] < 1 || bytes_[4] > 3 ||
            bytes_[5] >= reticulum_group_keys::kSlots ||
            !reticulum_group_keys::validDestination(bytes_.data() + 8)) return false;
        for (std::size_t index : {std::size_t{6}, std::size_t{7}})
            if (bytes_[index] != 0 && bytes_[index] != 32 && bytes_[index] != 64) return false;
        for (std::size_t at : {kBeforeMeta, kAfterMeta})
            if (bytes_[at] > 1 || bytes_[at + 1] > 1 ||
                !std::memchr(bytes_.data() + at + 2, 0, 32)) return false;
        if ((!bytes_[kBeforeMeta] && !bytes_[kAfterMeta]) ||
            (bytes_[kAfterMeta] && bytes_[7] == 0) ||
            (!bytes_[kAfterMeta] && bytes_[7] != 0)) return false;
        const uint32_t crc = checksum(bytes_.data(), kSize - 4);
        for (unsigned index = 0; index < 4; ++index)
            if (bytes_[kSize - 4 + index] != uint8_t(crc >> (index * 8))) return false;
        return true;
    }

    void encodeGroup(std::size_t at, const Group& group)
    {
        if (!chat::hasReticulumDestinationIdentity(group.identity)) return;
        bytes_[at] = 1;
        bytes_[at + 1] = group.enabled ? 1 : 0;
        std::memcpy(bytes_.data() + at + 2, group.name, 32);
    }

    bool prepare(std::size_t slot, const Group& before, const Group& after, const Secret* key)
    {
        const bool before_present = chat::hasReticulumDestinationIdentity(before.identity);
        const bool after_present = chat::hasReticulumDestinationIdentity(after.identity);
        if ((!before_present && !after_present) ||
            (after_present && (!key || !key->valid() || !chat::validReticulumGroupName(after.name))) ||
            (before_present && after_present &&
             !chat::sameReticulumDestinationHash(before.identity, after.identity)) ||
            !std::memchr(before.name, 0, sizeof(before.name))) return false;
        std::memcpy(bytes_.data(), "RGJ1", 4);
        bytes_[5] = static_cast<uint8_t>(slot);
        const auto& identity = after_present ? after.identity : before.identity;
        std::memcpy(bytes_.data() + 8, identity.destination_hash, 16);
        encodeGroup(kBeforeMeta, before);
        encodeGroup(kAfterMeta, after);
        Secret original;
        const auto read = reticulum_group_keys::detail::loadStored(bytes_.data() + 8, original);
        if (read != reticulum_group_keys::Result::Ok &&
            read != reticulum_group_keys::Result::Missing) return false;
        bytes_[6] = original.size;
        std::memcpy(bytes_.data() + kBeforeKey, original.bytes, original.size);
        if (after_present)
        {
            bytes_[7] = key->size;
            std::memcpy(bytes_.data() + kAfterKey, key->bytes, key->size);
        }
        return true;
    }

    bool write(Phase phase)
    {
        bytes_[4] = static_cast<uint8_t>(phase);
        const uint32_t crc = checksum(bytes_.data(), kSize - 4);
        for (unsigned index = 0; index < 4; ++index)
            bytes_[kSize - 4 + index] = uint8_t(crc >> (index * 8));
        return settings_store::put_blob(reticulum_group_keys::detail::kNamespace,
                                        reticulum_group_keys::detail::kJournalKey,
                                        bytes_.data(), bytes_.size());
    }

    bool remove()
    {
        return settings_store::put_blob(reticulum_group_keys::detail::kNamespace,
                                        reticulum_group_keys::detail::kJournalKey, nullptr, 0);
    }

    bool keyMatches(const Secret& current, bool after) const
    {
        const uint8_t size = bytes_[after ? 7 : 6];
        return current.size == size &&
               (size == 0 || !std::memcmp(current.bytes,
                                          bytes_.data() + (after ? kAfterKey : kBeforeKey), size));
    }

    bool applyKey(bool after)
    {
        Secret current;
        const auto read = reticulum_group_keys::detail::loadStored(bytes_.data() + 8, current);
        if (read != reticulum_group_keys::Result::Ok &&
            read != reticulum_group_keys::Result::Missing) return false;
        // Rollback is confined to this full destination and the two values
        // proven by this journal. Never erase or replace an unknown old key.
        if (!keyMatches(current, false) && !keyMatches(current, true)) return false;
        if (keyMatches(current, after)) return true;
        if (bytes_[after ? 7 : 6] == 0)
        {
            const auto result = reticulum_group_keys::erase(bytes_.data() + 8);
            return result == reticulum_group_keys::Result::Ok ||
                   result == reticulum_group_keys::Result::Missing;
        }
        Secret desired;
        desired.size = bytes_[after ? 7 : 6];
        std::memcpy(desired.bytes, bytes_.data() + (after ? kAfterKey : kBeforeKey), desired.size);
        return reticulum_group_keys::save(bytes_.data() + 8, desired) == reticulum_group_keys::Result::Ok;
    }

    void project(Group& group, bool after) const
    {
        const std::size_t at = after ? kAfterMeta : kBeforeMeta;
        group = Group{};
        if (!bytes_[at]) return;
        group.enabled = bytes_[at + 1] != 0;
        std::memcpy(group.name, bytes_.data() + at + 2, sizeof(group.name));
        group.identity = chat::makeReticulumDestinationIdentity(bytes_.data() + 8);
    }

    bool groupMatches(const Group& group, bool after) const
    {
        const std::size_t at = after ? kAfterMeta : kBeforeMeta;
        if (!bytes_[at]) return !chat::hasReticulumDestinationIdentity(group.identity);
        return chat::hasReticulumDestinationIdentity(group.identity) &&
               !std::memcmp(group.identity.destination_hash, bytes_.data() + 8, 16) &&
               group.enabled == (bytes_[at + 1] != 0) &&
               !std::strncmp(group.name, reinterpret_cast<const char*>(bytes_.data() + at + 2), sizeof(group.name));
    }

    bool finishRecovery(app::AppConfig& config, void* context, PersistFn persist)
    {
        if (!persist) return false;
        auto& group = config.reticulumConfig().reticulum_groups[bytes_[5]];
        if (!groupMatches(group, false) && !groupMatches(group, true)) return false;
        const bool committed = bytes_[4] == static_cast<uint8_t>(Phase::Committed);
        // A prepared operation never produced a successful commit decision.
        // Record the abort durably before touching either original owner.
        if (!committed && bytes_[4] != static_cast<uint8_t>(Phase::Aborted) &&
            !write(Phase::Aborted)) return false;
        if (!applyKey(committed)) return false;
        project(group, committed);
        if (!persist(context, app::AppConfigChangeSet::mesh())) return false;
        return remove();
    }

    bool abort(app::AppConfigEdit& edit)
    {
        auto& group = edit.config().reticulumConfig().reticulum_groups[bytes_[5]];
        project(group, false);
        if (!write(Phase::Aborted)) return false;
        if (!applyKey(false) || !edit.persist(app::AppConfigChangeSet::mesh())) return false;
        return remove();
    }
};

inline bool recover(app::AppConfig& config, void* context, app::AppConfigEdit::PersistFn persist)
{
    return GroupEditJournal::recover(config, context, persist);
}

inline bool recover(app::AppConfigEdit& edit)
{
    if (!edit) return false;
    return recover(edit.config(), &edit, [](void* context, app::AppConfigChangeSet changes)
                   { return static_cast<app::AppConfigEdit*>(context)->persist(changes); });
}
} // namespace platform::ui::reticulum_group_edits
