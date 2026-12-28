#pragma once

#include "ui/presentation_sources/communication_product.h"
#if defined(TRAIL_MATE_LINUX_APRS)
#include "ui_aprs_runtime/map_layer.h"
#endif
#include <memory>

namespace ui::presentation_sources
{
// One optional overlay per network. A missing overlay has no pointer, timer,
// registration or allocation. Release children before destroying the map.
template <class Network, class Layer = typename Network::Layer>
struct NetworkOverlay
{
    std::unique_ptr<Layer> layer;

    template <class Parent, class Project>
    void mount(Parent parent, void* context, Project project)
    {
        layer = std::make_unique<Layer>(parent, context, project);
    }

    void reset() { layer.reset(); }
};

template <class Network>
struct NetworkOverlay<Network, void>
{
    template <class... Args>
    void mount(Args...) {}
    void reset() {}
};

template <class Networks>
class CommunicationOverlays
{
  public:
    template <class Parent, class Project>
    void mount(Parent parent, void* context, Project project)
    {
        Networks::forEach([&](auto network)
                          { std::get<NetworkOverlay<decltype(network)>>(layers_).mount(parent, context, project); });
    }

    void reset()
    {
        Networks::forEach([&](auto network)
                          { std::get<NetworkOverlay<decltype(network)>>(layers_).reset(); });
    }

  private:
    template <class Network>
    using Slot = NetworkOverlay<Network>;
    typename Networks::template Resources<Slot> layers_;
};
} // namespace ui::presentation_sources
