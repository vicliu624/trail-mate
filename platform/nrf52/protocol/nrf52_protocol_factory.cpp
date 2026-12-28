#include "platform/nrf52/protocol/nrf52_protocol_factory.h"

#include "chat/infra/mesh_adapter_router_core.h"
#include "chat/infra/mesh_backend_registry.h"
#include "platform/nrf52/arduino_common/chat/infra/meshcore/meshcore_radio_adapter.h"
#include "platform/nrf52/arduino_common/chat/infra/meshtastic/meshtastic_radio_adapter.h"

namespace platform::nrf52::protocol
{
namespace
{
using Backends = chat::infra::MeshBackendRegistry<
    chat::infra::MeshBackend<chat::MeshProtocol::Meshtastic, arduino_common::chat::meshtastic::MeshtasticRadioAdapter>,
    chat::infra::MeshBackend<chat::MeshProtocol::MeshCore, arduino_common::chat::meshcore::MeshCoreRadioAdapter>>;
static_assert(Backends::supports(startupProtocol(arduino_common::settings_file::StoreStatus::NotFound, {})));
} // namespace

bool supportsProtocol(chat::MeshProtocol protocol)
{
    return Backends::supports(protocol);
}

bool selectProtocol(chat::MeshAdapterRouterCore& router, chat::MeshProtocol selected,
                    const chat::runtime::SelfIdentityProvider* identity_provider,
                    chat::contacts::ContactService* contact_service)
{
    if (!Backends::supports(selected)) return false;
    if (router.hasBackend()) return router.setActiveProtocol(selected);

    // Build off-line so a failed allocation cannot leave another protocol
    // active. Only the selected backend is subsequently applied to the board.
    chat::MeshAdapterRouterCore pending;
    for (auto protocol : Backends::protocols)
    {
        if (!pending.installBackend(protocol, Backends::create(protocol, identity_provider, contact_service))) return false;
    }
    if (!pending.setActiveProtocol(selected)) return false;
    router = std::move(pending);
    return true;
}

} // namespace platform::nrf52::protocol
