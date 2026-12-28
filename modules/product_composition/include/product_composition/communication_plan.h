#pragma once

#include <cstddef>
#include <tuple>

namespace product_composition
{
// One selected network can share the product with independently addressed
// services. Adapters are stateless. The target owns the ports, UI resources
// and queues. Registration order is never a protocol or a stored address.
template <class Primary, class... Independent>
struct CommunicationPlan
{
    using Network = Primary;
    static constexpr std::size_t count = 1 + sizeof...(Independent);

    template <class Visitor>
    static constexpr void forEachIndependent(Visitor visit)
    {
        (void)visit;
        (visit(Independent{}), ...);
    }

    template <class Visitor>
    static constexpr void forEach(Visitor visit)
    {
        visit(Primary{});
        forEachIndependent(visit);
    }

    // Dashboard previews and badge counts must enumerate exactly the same
    // independent owners as the conversation workspace.
    template <class Visitor>
    static constexpr void forEachInbox(Visitor visit)
    {
        forEachIndependent([&](auto network)
                           { visit(typename decltype(network)::Inbox{}); });
    }

    // A component allocates only the per-adapter state it uses. Empty slots
    // (for example a network without an extra map layer) carry no buffers.
    template <template <class> class Slot>
    using Resources = std::tuple<Slot<Primary>, Slot<Independent>...>;

    // Fill caller storage in place. A stale or duplicate owner must never
    // route an operation to the first implementation in registration order.
    template <class Ports, class Route, std::size_t Size>
    static bool bind(Ports& ports, Route (&routes)[Size])
    {
        static_assert(Size == count);
        std::size_t used = 0;
        bool valid = true;
        forEach([&](auto adapter)
                {
                    if (!valid) return;
                    auto& route = routes[used];
                    route = adapter.conversation(ports);
                    using Owner = decltype(route.protocol);
                    if (route.protocol == Owner::None || route.protocol == Owner::Mixed ||
                        route.protocol != adapter.owner(ports) || !route.source || !route.sink || !route.actions)
                        valid = false;
                    for (std::size_t i = 0; i < used; ++i)
                        if (routes[i].protocol == route.protocol) valid = false;
                    ++used; });
        if (!valid)
            for (auto& route : routes) route = {};
        return valid;
    }
};
} // namespace product_composition
