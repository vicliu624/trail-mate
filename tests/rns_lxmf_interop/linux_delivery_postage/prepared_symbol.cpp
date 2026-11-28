#include "chat/linux_reticulum_links.h"
bool preparedSymbol(const trailmate::linux_app::LinuxReticulumLinks& links, const uint8_t* destination,
                    const uint8_t* key, chat::lxmf::ByteSpan envelope, const uint8_t* hash,
                    chat::lxmf::runtime::ResourcePayloadBuffer& output, uint8_t* transient, const uint8_t* ratchet)
{
    return links.encodePropagatedEnvelope(destination, key, envelope, hash, output, transient, ratchet);
}
