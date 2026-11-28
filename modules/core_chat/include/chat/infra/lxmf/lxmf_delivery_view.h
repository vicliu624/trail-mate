/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

#pragma once

#include "chat/infra/lxmf/lxmf_delivery_runtime.h"
#include "chat/infra/lxmf/lxmf_payload_view.h"

namespace chat::lxmf::runtime
{
struct BorrowedText
{
    ByteSpan bytes;
    const char* data() const { return reinterpret_cast<const char*>(bytes.data); }
    size_t size() const { return bytes.size; }
    bool empty() const { return bytes.size == 0; }
};
struct BorrowedData
{
    ByteSpan bytes;
    const uint8_t* data() const { return bytes.data; }
    size_t size() const { return bytes.size; }
    bool empty() const { return bytes.size == 0; }
};
struct BorrowedLxmfDelivery
{
    LxmfDeliveryKind kind = LxmfDeliveryKind::None;
    struct Text
    {
        MeshIncomingText incoming; // text stays empty; queue copies bytes directly.
        BorrowedText text;
        TextPayloadView payload;
    } text;
    struct AppData
    {
        MeshIncomingData incoming;
        BorrowedData payload;
    } app_data;
};

// Input owner remains alive through the synchronous business queue/handler.
// This function does not allocate or copy text into MeshIncomingText::text.
bool materialiseBorrowedTextDelivery(const TextPayloadView& payload,
                                     const LxmfDeliveryContext& context,
                                     BorrowedLxmfDelivery* output);
bool materialiseBorrowedDelivery(const uint8_t* payload, size_t size,
                                 const LxmfDeliveryContext& context,
                                 BorrowedLxmfDelivery* output,
                                 const msgpack::Reader::MemoryPolicy* memory = nullptr);
bool isAppDataPayloadView(const uint8_t* payload, size_t size);
} // namespace chat::lxmf::runtime
