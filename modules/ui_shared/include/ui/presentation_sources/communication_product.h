#pragma once

#include "../../../../product_composition/include/product_composition/communication_plan.h"
#include "ui_presentation/chat/chat_identity.h"
#include "ui_presentation/contacts/directory.h"

namespace ui::aprs_runtime
{
class MapLayer;
}

namespace ui::presentation_sources
{
struct TeamInboxSource;
struct RadioInboxSource;

// This is the color shell's single registration list. Chat, compact inboxes
// and map overlays borrow independent ports, never a second service instance.
struct ActiveMesh
{
    using Layer = void;
    template <class Ports>
    static auto owner(Ports& ports) { return ports.active; }
    template <class Ports>
    static auto conversation(Ports& ports) { return ports.mesh(); }

    template <class Capabilities>
    static constexpr directory::Sections directory(const Capabilities& capabilities,
                                                   bool readable_team, bool local_discovery)
    {
        return {capabilities.announced, capabilities.import_address, capabilities.groups,
                capabilities.channels, capabilities.team && readable_team, capabilities.discover && local_discovery};
    }
};

struct CurrentTeam
{
    using Layer = void;
    using Inbox = TeamInboxSource;
    template <class Ports>
    static constexpr auto owner(Ports&) { return chat::ChatProtocolKind::TrailMate; }
    template <class Ports>
    static auto conversation(Ports& ports) { return ports.team(); }
};

#if defined(TRAIL_MATE_LINUX_APRS)
struct StationNetwork
{
    using Layer = ::ui::aprs_runtime::MapLayer;
    using Inbox = RadioInboxSource;
    template <class Ports>
    static constexpr auto owner(Ports&) { return chat::ChatProtocolKind::Aprs; }
    template <class Ports>
    static auto conversation(Ports&);
};
#endif

using ProductCommunication = ::product_composition::CommunicationPlan<ActiveMesh
#if !defined(GAT562_NO_TEAM) || !GAT562_NO_TEAM
                                                                      ,
                                                                      CurrentTeam
#endif
#if defined(TRAIL_MATE_LINUX_APRS)
                                                                      ,
                                                                      StationNetwork
#endif
                                                                      >;
} // namespace ui::presentation_sources
