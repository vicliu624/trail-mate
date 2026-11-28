/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/Reticulum
 * Copyright (c) 2016-2026 Mark Qvist (Reticulum-derived portions).
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

#include "chat/infra/lxmf/lxmf_delivery_view.h"
#include <cstring>

namespace chat::lxmf::runtime
{
namespace
{
uint32_t read32(const uint8_t* data)
{
    return (uint32_t{data[0]} << 24) | (uint32_t{data[1]} << 16) |
           (uint32_t{data[2]} << 8) | data[3];
}
} // namespace

bool isAppDataPayloadView(const uint8_t* payload, size_t size)
{
    return payload && size >= 18 && std::memcmp(payload, "TMAP", 4) == 0 && payload[4] == 1;
}

bool materialiseBorrowedTextDelivery(const TextPayloadView& payload,
                                     const LxmfDeliveryContext& context,
                                     BorrowedLxmfDelivery* output)
{
    if (!output) return false;
    *output = {};
    auto& incoming = output->text.incoming;
    incoming.channel = ChannelId::PRIMARY;
    incoming.from = context.peer_node_id;
    incoming.to = context.destination_is_group ? 0 : context.local_node_id;
    incoming.msg_id = context.message_id;
    incoming.timestamp = context.timestamp_s;
    incoming.hop_limit = 0xFF;
    incoming.encrypted = context.encrypted;
    incoming.has_reticulum_lxmf_hash = context.has_message_hash;
    std::memcpy(incoming.reticulum_lxmf_hash, context.message_hash, sizeof(incoming.reticulum_lxmf_hash));
    incoming.reticulum_identity = hasReticulumDestinationIdentity(context.conversation_identity)
                                      ? context.conversation_identity
                                      : context.peer_identity;
    incoming.source_unverified = context.source_unverified;
    incoming.rx_meta = context.rx_meta;
    output->text.text.bytes = payload.content;
    output->text.payload = payload;
    output->kind = LxmfDeliveryKind::Text;
    return true;
}

bool materialiseBorrowedDelivery(const uint8_t* payload, size_t size,
                                 const LxmfDeliveryContext& context,
                                 BorrowedLxmfDelivery* output,
                                 const msgpack::Reader::MemoryPolicy* memory)
{
    if (!output) return false;
    *output = {};
    if (isAppDataPayloadView(payload, size))
    {
        auto& incoming = output->app_data.incoming;
        incoming.portnum = read32(payload + 6);
        incoming.from = context.peer_node_id;
        incoming.to = context.local_node_id;
        incoming.packet_id = read32(payload + 10);
        incoming.request_id = read32(payload + 14);
        incoming.channel = ChannelId::PRIMARY;
        incoming.want_response = (payload[5] & 1) != 0;
        incoming.rx_meta = context.rx_meta;
        output->app_data.payload.bytes = {payload + 18, size - 18};
        output->kind = LxmfDeliveryKind::AppData;
        return true;
    }
    TextPayloadView text;
    return unpackTextPayloadView(payload, size, &text, memory) && materialiseBorrowedTextDelivery(text, context, output);
}
} // namespace chat::lxmf::runtime
