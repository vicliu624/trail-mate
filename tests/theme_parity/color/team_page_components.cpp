#include "../../../modules/ui_shared/src/ui/screens/team/team_page_components.cpp"
#include <cassert>

// Populate only the read model. The production view, group and navigation
// callbacks own every subsequent transition, including the safety prompt.
void populate_team(int route)
{
    using namespace team::ui;
    assert(route == 44 || route == 83 || route == 45);
    auto& state = team_page_state();
    state.in_team = state.self_is_leader = true;
    state.team_name = "Ridgeline";
    state.has_team_id = state.has_team_psk = true;
    state.security_round = 7;
    state.waiting_new_keys = false;
    const auto epoch = sys::epoch_seconds_now();
    const auto now = epoch >= 1577836800u ? epoch : now_secs();
    state.last_update_s = now > 17 ? now - 17 : now;
    state.members.clear();
    for (uint32_t i = 0; i < 9; ++i)
    {
        const auto id = 0x308A41C0u + i;
        const auto age = i * 120;
        const auto seen = now > age ? now - age : 0u;
        state.members.push_back({id, ::ui::team_presentation::shortTeamMemberLabel(id),
                                 i < 4, i == 0, seen, static_cast<uint8_t>(i % 6)});
    }
    state.selected_member_index = route == 45 ? 1 : -1;
    state.nav_stack.clear();
    if (route != 44) state.nav_stack.push_back(TeamPage::TeamHome);
    if (route == 45) state.nav_stack.push_back(TeamPage::Members);
    state.page = route == 83 ? TeamPage::Members : route == 45 ? TeamPage::MemberDetail
                                                               : TeamPage::TeamHome;
    render_page();
}

int team_route()
{
    using namespace team::ui;
    switch (team_page_state().page)
    {
    case TeamPage::TeamHome:
    case TeamPage::StatusInTeam:
    case TeamPage::StatusNotInTeam:
        return 44;
    case TeamPage::Members:
        return 83;
    case TeamPage::MemberDetail:
        return 45;
    case TeamPage::KickConfirm:
        return 47;
    default:
        return -1;
    }
}

int team_focus()
{
    const auto& view = team::ui::team_page_lvgl_context();
    auto* focused = ::app_g ? lv_group_get_focused(::app_g) : nullptr;
    if (!focused) return -1;
    for (auto* item : view.list_items)
    {
        if (item != focused) continue;
        assert(lv_obj_is_visible(item));
        return static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(item)));
    }
    for (int i = 0; i < 3; ++i)
        if (view.action_btns[i] == focused) return i;
    return focused == view.default_focus ? -2 : -1;
}

uint32_t team_member_id()
{
    const auto& state = team::ui::team_page_state();
    const int index = team_route() == 83 ? team_focus() : state.selected_member_index;
    if (index < 0 || index >= static_cast<int>(state.members.size())) return 0;
    return state.members[index].node_id;
}

void team_fixture(int route)
{
    using namespace team::ui;
    auto& state = team_page_state();
    state.in_team = state.self_is_leader = true;
    state.team_name = "Ridgeline";
    state.members = {{0x384d238, "Lin", true, true}, {0x832113, "Camper", true, false}};
    state.selected_member_index = 1;
    state.page = route == 83 ? TeamPage::Members : route == 45 ? TeamPage::MemberDetail
                                               : route == 47   ? TeamPage::KickConfirm
                                                               : TeamPage::TeamHome;
    render_page();
}
