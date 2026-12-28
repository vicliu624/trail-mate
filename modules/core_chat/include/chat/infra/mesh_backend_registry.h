#pragma once

#include "chat/infra/mesh_protocol_traits.h"
#include "chat/ports/i_mesh_adapter.h"
#include <array>
#include <memory>
#include <type_traits>
#include <utility>

namespace chat::infra
{
template <MeshProtocol Protocol, typename Implementation>
struct MeshBackend
{
    static constexpr MeshProtocol protocol = Protocol;
    using Adapter = Implementation;
};

// A target describes only the concrete drivers it builds. Protocol IDs,
// aliases and slot ownership come from the shared protocol declarations.
template <typename... Entries>
struct MeshBackendRegistry
{
    inline static constexpr std::array<MeshProtocol, sizeof...(Entries)> protocols{Entries::protocol...};
    static constexpr bool valid()
    {
        uint8_t slots = 0;
        for (const auto protocol : protocols)
        {
            const auto slot = protocolSlot(protocol);
            if (slot >= kProtocolSlotCount || protocol != canonicalMeshProtocol(protocol) || (slots & (1U << slot))) return false;
            slots |= static_cast<uint8_t>(1U << slot);
        }
        return sizeof...(Entries) != 0;
    }
    static_assert(valid(), "Register each declared canonical backend at most once");
    static_assert((std::is_base_of_v<IMeshAdapter, typename Entries::Adapter> && ...));

    static constexpr bool supports(MeshProtocol requested)
    {
        const auto owner = canonicalMeshProtocol(requested);
        return ((owner == Entries::protocol) || ...);
    }

    template <typename... Args>
    static std::unique_ptr<IMeshAdapter> create(MeshProtocol requested, Args&&... args)
    {
        std::unique_ptr<IMeshAdapter> result;
        const auto owner = canonicalMeshProtocol(requested);
        const auto select = [&](auto entry)
        {
            using Driver = typename decltype(entry)::Adapter;
            if (owner == entry.protocol)
                result.reset(new Driver(std::forward<Args>(args)...));
        };
        (select(Entries{}), ...);
        return result;
    }
};
} // namespace chat::infra
