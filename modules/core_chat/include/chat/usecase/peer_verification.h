#pragma once

#include "chat/usecase/contact_service.h"

namespace chat::contacts
{
// One verified subject per active challenge. No directory pointers, no
// current-protocol fallback and no attempt to persist the challenge itself.
struct VerificationSubject
{
    PeerBrowseEntry entry{};
    std::array<uint8_t, 32> credential{};

    bool capture(const ContactService& service, MeshProtocol protocol, uint32_t node)
    {
        *this = {};
        if ((protocol != MeshProtocol::Meshtastic && protocol != MeshProtocol::MeshCore) ||
            !node || node == UINT32_MAX || !service.findEntry(node, entry) || entry.protocol != protocol ||
            !service.hasUniqueAddress(entry) || !service.readVerificationKey(entry, credential.data()))
        {
            *this = {};
            return false;
        }
        return true;
    }

    bool matches(const ContactService& service, MeshProtocol protocol, uint32_t node) const
    {
        if (!entry.key().isValid() || entry.protocol != protocol || entry.node_id != node ||
            !service.hasUniqueAddress(entry)) return false;
        std::array<uint8_t, 32> current{};
        return service.readVerificationKey(entry, current.data()) && current == credential;
    }

    bool confirm(ContactService& service, MeshProtocol protocol, uint32_t node) const
    {
        return matches(service, protocol, node) &&
               service.setNodeKeyManuallyVerified(entry, true, credential.data());
    }
};
} // namespace chat::contacts
