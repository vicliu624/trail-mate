#pragma once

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
    StorageError,
};

// Use the caller's existing edit lease provider. The journal persists metadata
// and secret storage together, so a second ordinary config save is incorrect.
// Inline to reuse the event handler's scratch space on ESP. Out-of-line calls
// keep both the validation and transaction stack frames live during storage I/O.
template <typename ConfigFacade>
[[gnu::always_inline]] inline GroupCommandResult saveContactGroup(
    ConfigFacade& facade, const chat::ReticulumPeerIdentity& identity, const char* name, const char* key_text)
{
    namespace edits = ::platform::ui::reticulum_group_edits;
    namespace keys = ::platform::ui::reticulum_group_keys;
    auto edit = facade.beginConfigEdit();
    if (!edit) return GroupCommandResult::Busy;
    if (!edits::recover(edit)) return GroupCommandResult::RecoveryPending;

    const auto& groups = edit.config().reticulumConfig().reticulum_groups;
    std::size_t slot = chat::kReticulumGroupDestinationMaxCount;
    for (std::size_t index = 0; index < chat::kReticulumGroupDestinationMaxCount; ++index)
    {
        const auto& current = groups[index].identity;
        if (chat::hasReticulumDestinationIdentity(current))
        {
            if (chat::sameReticulumDestinationHash(current, identity)) slot = index;
        }
        else if (slot == chat::kReticulumGroupDestinationMaxCount)
        {
            slot = index;
        }
    }
    if (slot == chat::kReticulumGroupDestinationMaxCount) return GroupCommandResult::Full;

    keys::Secret key;
    if (key_text && key_text[0])
    {
        if (!keys::parseHex(key_text, key)) return GroupCommandResult::InvalidKey;
    }
    else if (keys::load(identity.destination_hash, key) != keys::Result::Ok)
    {
        return GroupCommandResult::MissingKey;
    }

    chat::ReticulumGroupDestinationConfig group{};
    group.enabled = true;
    std::snprintf(group.name, sizeof(group.name), "%s", name);
    group.identity = identity;
    const auto saved = edits::GroupEditJournal::commit(edit, slot, group, &key);
    if (saved == edits::Result::Uncertain) return GroupCommandResult::RecoveryPending;
    if (saved != edits::Result::Ok) return GroupCommandResult::StorageError;
    edit.finishPersisted();
    facade.applyMeshConfig();
    return GroupCommandResult::Saved;
}

template <typename ConfigFacade>
[[gnu::always_inline]] inline GroupCommandResult removeContactGroup(
    ConfigFacade& facade, const chat::ReticulumPeerIdentity& identity)
{
    namespace edits = ::platform::ui::reticulum_group_edits;
    auto edit = facade.beginConfigEdit();
    if (!edit) return GroupCommandResult::Busy;
    if (!edits::recover(edit)) return GroupCommandResult::RecoveryPending;
    const auto& groups = edit.config().reticulumConfig().reticulum_groups;
    for (std::size_t slot = 0; slot < chat::kReticulumGroupDestinationMaxCount; ++slot)
    {
        if (!chat::sameReticulumDestinationHash(groups[slot].identity, identity)) continue;
        static constexpr chat::ReticulumGroupDestinationConfig removed{};
        if (edits::GroupEditJournal::commit(edit, slot, removed, nullptr) != edits::Result::Ok)
            return GroupCommandResult::StorageError;
        break;
    }
    edit.finishPersisted();
    facade.applyMeshConfig();
    return GroupCommandResult::Saved;
}
} // namespace ui::presentation_sources
