#pragma once

#include "chat/domain/reticulum_group_name.h"
#include "platform/ui/reticulum_group_edit.h"
#include <cstdio>

namespace ui::presentation_sources
{
enum class GroupCommandResult
{
    Saved,
    Busy,
    RecoveryPending,
    Full,
    InvalidKey,
    MissingKey,
    AlreadyExists,
    NotFound,
    InvalidDestination,
    InvalidName,
    StorageError,
};

// Use the caller's existing edit lease provider. The journal persists metadata
// and secret storage together, so a second ordinary config save is incorrect.
// Inline to reuse the event handler's scratch space on ESP. Out-of-line calls
// keep both the validation and transaction stack frames live during storage I/O.
template <typename ConfigFacade>
[[gnu::always_inline]] inline GroupCommandResult saveContactGroup(
    ConfigFacade& facade, const ::chat::ReticulumPeerIdentity& identity, const char* name, const char* key_text,
    const ::chat::ReticulumPeerIdentity* original = nullptr)
{
    namespace edits = ::platform::ui::reticulum_group_edits;
    namespace keys = ::platform::ui::reticulum_group_keys;
    // Only legacy, non-interactive callers omit original for an upsert.
    // An empty original is create-only. A populated original is edit-only.
    const bool editing = original && ::chat::hasReticulumDestinationIdentity(*original);
    if (!::chat::hasReticulumDestinationIdentity(identity) ||
        ::chat::isAllZeroKeyBytes(identity.destination_hash, sizeof(identity.destination_hash)) ||
        (editing && !::chat::sameReticulumDestinationHash(*original, identity)))
        return GroupCommandResult::InvalidDestination;
    if (!::chat::validReticulumGroupName(name)) return GroupCommandResult::InvalidName;
    auto edit = facade.beginConfigEdit();
    if (!edit) return GroupCommandResult::Busy;
    if (!edits::recover(edit)) return GroupCommandResult::RecoveryPending;

    const auto& groups = edit.config().reticulumConfig().reticulum_groups;
    std::size_t slot = ::chat::kReticulumGroupDestinationMaxCount;
    bool found = false;
    for (std::size_t index = 0; index < ::chat::kReticulumGroupDestinationMaxCount; ++index)
    {
        const auto& current = groups[index].identity;
        if (::chat::hasReticulumDestinationIdentity(current))
        {
            if (!::chat::sameReticulumDestinationHash(current, identity)) continue;
            if (found || (original && !editing)) return GroupCommandResult::AlreadyExists;
            slot = index;
            found = true;
        }
        else if (slot == ::chat::kReticulumGroupDestinationMaxCount)
        {
            slot = index;
        }
    }
    if (editing && !found) return GroupCommandResult::NotFound;
    if (slot == ::chat::kReticulumGroupDestinationMaxCount) return GroupCommandResult::Full;

    keys::Secret key;
    if (key_text && key_text[0])
    {
        if (!keys::parseHex(key_text, key)) return GroupCommandResult::InvalidKey;
    }
    else
    {
        if (original && !editing) return GroupCommandResult::MissingKey;
        const auto loaded = keys::load(identity.destination_hash, key);
        if (loaded == keys::Result::Missing) return GroupCommandResult::MissingKey;
        if (loaded != keys::Result::Ok) return GroupCommandResult::StorageError;
    }

    ::chat::ReticulumGroupDestinationConfig group{};
    group.enabled = true;
    std::snprintf(group.name, sizeof(group.name), "%s", name);
    group.identity = identity;
    const auto saved = edits::GroupEditJournal::commit(edit, slot, group, &key);
    if (saved == edits::Result::Uncertain) return GroupCommandResult::RecoveryPending;
    if (saved == edits::Result::Busy) return GroupCommandResult::Busy;
    if (saved != edits::Result::Ok) return GroupCommandResult::StorageError;
    edit.finishPersisted();
    facade.applyMeshConfig();
    return GroupCommandResult::Saved;
}

template <typename ConfigFacade>
[[gnu::always_inline]] inline GroupCommandResult removeContactGroup(
    ConfigFacade& facade, const ::chat::ReticulumPeerIdentity& identity)
{
    namespace edits = ::platform::ui::reticulum_group_edits;
    auto edit = facade.beginConfigEdit();
    if (!edit) return GroupCommandResult::Busy;
    if (!edits::recover(edit)) return GroupCommandResult::RecoveryPending;
    const auto& groups = edit.config().reticulumConfig().reticulum_groups;
    std::size_t match = ::chat::kReticulumGroupDestinationMaxCount;
    for (std::size_t slot = 0; slot < ::chat::kReticulumGroupDestinationMaxCount; ++slot)
    {
        if (!::chat::sameReticulumDestinationHash(groups[slot].identity, identity)) continue;
        if (match != ::chat::kReticulumGroupDestinationMaxCount) return GroupCommandResult::AlreadyExists;
        match = slot;
    }
    if (match == ::chat::kReticulumGroupDestinationMaxCount) return GroupCommandResult::NotFound;
    static constexpr ::chat::ReticulumGroupDestinationConfig removed{};
    const auto result = edits::GroupEditJournal::commit(edit, match, removed, nullptr);
    if (result == edits::Result::Uncertain) return GroupCommandResult::RecoveryPending;
    if (result == edits::Result::Busy) return GroupCommandResult::Busy;
    if (result != edits::Result::Ok) return GroupCommandResult::StorageError;
    edit.finishPersisted();
    facade.applyMeshConfig();
    return GroupCommandResult::Saved;
}
} // namespace ui::presentation_sources
