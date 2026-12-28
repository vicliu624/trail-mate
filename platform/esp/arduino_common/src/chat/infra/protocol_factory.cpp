/**
 * @file protocol_factory.cpp
 * @brief Factory for creating protocol-specific mesh adapters
 */

#include "platform/esp/arduino_common/chat/infra/protocol_factory.h"
#include "board/LoraBoard.h"
#include "chat/infra/mesh_backend_registry.h"
#include "platform/esp/arduino_common/chat/infra/meshcore/meshcore_adapter.h"
#include "platform/esp/arduino_common/chat/infra/meshtastic/mt_adapter.h"
#include "platform/esp/arduino_common/chat/infra/reticulum/reticulum_adapter.h"

namespace chat
{

std::unique_ptr<IMeshAdapter> ProtocolFactory::createAdapter(MeshProtocol protocol,
                                                             LoraBoard& board,
                                                             IMeshPeerDirectory* peer_directory)
{
    using Backends = infra::MeshBackendRegistry<
        infra::MeshBackend<MeshProtocol::Meshtastic, meshtastic::MtAdapter>,
        infra::MeshBackend<MeshProtocol::MeshCore, meshcore::MeshCoreAdapter>,
        infra::MeshBackend<MeshProtocol::Reticulum, reticulum::ReticulumAdapter>>;
    return Backends::create(protocol, board, peer_directory);
}

} // namespace chat
