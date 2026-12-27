#include "../../../modules/ui_shared/src/ui/screens/team/team_page_components.cpp"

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
