#pragma once

#include "platform/ui/team_ui_store_runtime.h"
#include <cassert>

// Exercise the same sender clock, full ID and replay rules on every provider.
inline void checkTeamChatRecovery(team::ui::ITeamUiChatLogStore& log, const team::TeamId& id)
{
    using Type = team::proto::TeamChatType;
    auto source = team::TeamChatSource{4, 77, true};
    const std::vector<uint8_t> body{'o', 'k'};
    assert(log.appendText(id, 11, true, 50, "legacy"));
    assert(!log.latestReceived(id));
    const auto first = log.recordIncoming(id, 11, 50, Type::Text, body, source, 0);
    assert(first.saved && first.inserted && first.received == 1);
    auto replay = log.recordIncoming(id, 11, 50, Type::Text, body, source, 0);
    assert(replay.saved && !replay.inserted && replay.received == 1);
    ++source.wire_id;
    assert(log.recordIncoming(id, 11, 50, Type::Text, body, source, 1).received == 2);
    --source.wire_id;
    replay = log.recordIncoming(id, 11, 50, Type::Text, body, source, 1);
    assert(replay.saved && !replay.inserted && replay.received == 2);
    ++source.round;
    assert(log.recordIncoming(id, 11, 50, Type::Text, body, source, 2).received == 3);
    assert(log.recordIncoming(id, 11, 51, Type::Text, body, source, 3).received == 4);
    assert(log.recordIncoming(id, 11, 51, Type::Text, {'n'}, source, 4).received == 5);
    assert(log.recordIncoming(id, 12, 51, Type::Text, body, source, 5).received == 6);
    source.sender_time = false;
    assert(log.recordIncoming(id, 11, 52, Type::Text, body, source, 6).received == 7);
    replay = log.recordIncoming(id, 11, 53, Type::Text, body, source, 6);
    assert(replay.saved && !replay.inserted && replay.received == 7);
    source.wire_id = 0;
    assert(log.recordIncoming(id, 11, 52, Type::Text, body, source, 7).received == 8);
    assert(log.recordIncoming(id, 11, 52, Type::Text, body, source, 8).received == 9);
    assert(log.latestReceived(id) == 9);
    std::vector<team::ui::TeamChatLogEntry> rows;
    assert(log.loadRecent(id, 16, rows) && rows.size() == 10 && rows.back().payload == body);
    team::ui::TeamUiSnapshot state;
    state.has_team_id = state.in_team = true;
    state.team_id = id;
    state.team_chat_received = 5;
    state.team_chat_unread = 1;
    team::ui::reconcileTeamChat(state, log);
    assert(state.team_chat_received == 9 && state.team_chat_unread == 5);
    team::ui::reconcileTeamChat(state, log);
    assert(state.team_chat_unread == 5);
    state.team_chat_unread = 0;
    team::ui::reconcileTeamChat(state, log);
    assert(!state.team_chat_unread);
    uint32_t received = 1, saturated = UINT32_MAX - 1;
    team::accountTeamChat(7, received, saturated);
    assert(received == 7 && saturated == UINT32_MAX);
}
