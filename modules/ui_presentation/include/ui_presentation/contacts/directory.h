#pragma once

#include <cstdint>

namespace ui::directory
{
// The display order, keyboard navigation and action admission all use
// these sections. A directory can offer both named groups and channels.
enum class Section : std::uint8_t
{
    Contacts,
    Nearby,
    Groups,
    Ignored,
    Broadcast,
    Team,
    Discover
};

struct Sections
{
    bool announced = false;
    bool import_address = false;
    bool groups = false;
    bool channels = false;
    bool team = false;
    bool discover = false;

    constexpr bool allows(Section section) const
    {
        switch (section)
        {
        case Section::Contacts:
        case Section::Nearby:
        case Section::Ignored:
            return true;
        case Section::Groups:
            return groups;
        case Section::Broadcast:
            return channels;
        case Section::Team:
            return team;
        case Section::Discover:
            return discover;
        }
        return false;
    }

    constexpr Section retain(Section selected) const
    {
        return allows(selected) ? selected : Section::Contacts;
    }
};
} // namespace ui::directory
