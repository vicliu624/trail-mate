#pragma once

#include "app/app_facade_access.h"
#include "chat/infra/mesh_protocol_utils.h"
#include "chat/usecase/contact_service.h"

namespace ui::presentation_sources
{
using ContactRows = std::vector<::chat::contacts::PeerDirectoryItem>;

inline bool readContactRows(bool nearby, ContactRows& rows)
{
    if (!app::hasAppFacade()) return false;
    const auto& service = app::messagingFacade().getContactService();
    rows = nearby ? service.getNearby() : service.getContacts();
    return true;
}

// Keep the selected destination, never a borrowed row or a mutable list offset.
struct ContactSelection
{
    uint32_t node = 0;
    ::chat::contacts::NodeProtocolType protocol{};
    ::chat::ReticulumPeerIdentity destination{};
    bool valid = false;

    void bind(const ::chat::contacts::PeerDirectoryItem& row)
    {
        node = row.node_id;
        protocol = row.protocol;
        destination = row.reticulum_identity;
        valid = true;
    }

    bool resolve(const ContactRows& rows, size_t& index) const
    {
        if (!valid) return false;
        auto matches = [&](const auto& row)
        {
            if (row.protocol != protocol || destination.valid != row.reticulum_identity.valid) return false;
            return destination.valid ? ::chat::sameReticulumDestinationHash(destination, row.reticulum_identity)
                                     : row.node_id == node;
        };
        if (index < rows.size() && matches(rows[index])) return true;
        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (!matches(rows[i])) continue;
            index = i;
            return true;
        }
        return false;
    }
};

inline bool reticulumActive()
{
    return app::hasAppFacade() && ::chat::infra::isReticulumMeshProtocol(app::configFacade().readConfig().mesh_protocol);
}

inline ::chat::NodeId selfNodeId()
{
    return app::messagingFacade().getSelfNodeId();
}

inline bool readSelfCoordinates(double& latitude, double& longitude)
{
    if (!app::hasAppFacade()) return false;
    const auto node = selfNodeId();
    if (!node) return false;
    const auto* self = app::messagingFacade().getContactService().getPeerByNodeId(node);
    if (!self || !self->position.valid) return false;
    latitude = self->position.latitude_i * 1e-7;
    longitude = self->position.longitude_i * 1e-7;
    return true;
}

inline size_t nearbyPeerCount()
{
    std::vector<::chat::contacts::PeerBrowseEntry> entries;
    auto& service = app::messagingFacade().getContactService();
    return service.browsePeers(::chat::MeshPeerDirectoryView::Nearby, "", entries).succeeded() ? entries.size() : 0;
}
} // namespace ui::presentation_sources
