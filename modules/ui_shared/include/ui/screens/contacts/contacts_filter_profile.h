#pragma once

#include "ui/screens/contacts/contacts_state.h"

namespace contacts::ui
{
struct Filter
{
    ContactsMode mode;
    const char* title;
    lv_obj_t* ContactsPageState::*handle;
};

// Slots survive a backend switch. The shared navigation controller binds
// each button exactly once, and skips hidden buttons when rebuilding focus.
inline constexpr Filter kFilters[] = {
    {ContactsMode::Contacts, "Contacts", &ContactsPageState::contacts_btn},
    {ContactsMode::Nearby, "Nearby", &ContactsPageState::nearby_btn},
    {ContactsMode::Groups, "Groups", &ContactsPageState::groups_btn},
    {ContactsMode::Ignored, "Ignored", &ContactsPageState::ignored_btn},
    {ContactsMode::Broadcast, "Broadcast", &ContactsPageState::broadcast_btn},
    {ContactsMode::Team, "Team", &ContactsPageState::team_btn},
    {ContactsMode::Discover, "Discover", &ContactsPageState::discover_btn},
};
inline constexpr std::size_t kFilterCount = sizeof(kFilters) / sizeof(kFilters[0]);

inline lv_obj_t* filterButton(const Filter& filter)
{
    return g_contacts_state.*filter.handle;
}
} // namespace contacts::ui
