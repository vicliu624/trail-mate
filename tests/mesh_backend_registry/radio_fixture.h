#pragma once

#include "chat/ports/i_mesh_adapter.h"
#include "platform/nrf52/protocol/nrf52_protocol_factory.h"
#include <cassert>

class LoraBoard
{
};

namespace chat
{
class IMeshPeerDirectory;
}

namespace fixture
{
using namespace chat;
inline unsigned constructions = 0;
inline unsigned transmissions = 0;

template <MeshProtocol P>
struct Radio : IMeshAdapter
{
    Radio() { ++constructions; }
    MeshProtocol backendProtocol() const override { return P; }
    bool isReady() const override { return true; }
    void applyConfig(const MeshConfig&) override {}
    bool sendText(ChannelId, const std::string&, MessageId*, NodeId) override
    {
        ++transmissions;
        return true;
    }
    bool sendAppData(ChannelId, uint32_t, const uint8_t*, size_t, NodeId, bool, MessageId, bool) override
    {
        ++transmissions;
        return true;
    }
    bool pollIncomingText(MeshIncomingText*) override { return false; }
    bool pollIncomingData(MeshIncomingData*) override { return false; }
    bool pollIncomingRawPacket(uint8_t*, size_t&, size_t) override { return false; }
};

template <MeshProtocol P>
struct EspRadio final : Radio<P>
{
    EspRadio(LoraBoard& board, IMeshPeerDirectory* peers)
        : hardware(board), directory(peers) {}
    LoraBoard& hardware;
    IMeshPeerDirectory* directory;
};

template <MeshProtocol P>
struct NrfRadio final : Radio<P>
{
    NrfRadio(const runtime::SelfIdentityProvider*, contacts::ContactService*) {}
};
} // namespace fixture

namespace chat::meshtastic
{
using MtAdapter = fixture::EspRadio<MeshProtocol::Meshtastic>;
}
namespace chat::meshcore
{
using MeshCoreAdapter = fixture::EspRadio<MeshProtocol::MeshCore>;
}
namespace chat::reticulum
{
using ReticulumAdapter = fixture::EspRadio<MeshProtocol::Reticulum>;
}
namespace platform::nrf52::arduino_common::chat::meshtastic
{
using MeshtasticRadioAdapter = fixture::NrfRadio<::chat::MeshProtocol::Meshtastic>;
}
namespace platform::nrf52::arduino_common::chat::meshcore
{
using MeshCoreRadioAdapter = fixture::NrfRadio<::chat::MeshProtocol::MeshCore>;
}
