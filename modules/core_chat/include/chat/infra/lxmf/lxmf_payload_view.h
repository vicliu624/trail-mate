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

#include "chat/infra/lxmf/lxmf_msgpack.h"
#include "chat/infra/lxmf/lxmf_wire.h"
#include <type_traits>

namespace chat::lxmf
{
// Encoded fields borrow the original MessagePack map, including unknown keys.
// Traversal never copies title, content, stamps, field values or PN messages.
struct TextPayloadView
{
    double timestamp = 0;
    ByteSpan title, content, encoded_fields, stamp;
    uint32_t field_count = 0;
    bool has_stamp = false;
};

struct FieldView
{
    ByteSpan encoded_key, encoded_value;
    uint32_t key = 0;
    bool numeric_key = false;
};

class FieldViewIterator
{
  public:
    explicit FieldViewIterator(const TextPayloadView& payload);
    bool next(FieldView& field);
    bool finished() const { return remaining_ == 0 && offset_ == fields_.size; }

  private:
    ByteSpan fields_;
    size_t offset_ = 0;
    uint32_t remaining_ = 0;
};

// Semantic validation uses the existing bounded, fallible map-key validator.
// Once validated, all field traversal is allocation-free. Failure clears output.
bool unpackTextPayloadView(const uint8_t* data, size_t size, TextPayloadView* output,
                           const msgpack::Reader::MemoryPolicy* memory = nullptr);
CustomDataResult extractCustomDataView(const TextPayloadView& payload,
                                       ByteSpan* type, ByteSpan* data);
bool findFieldView(const TextPayloadView& payload, uint32_t key, ByteSpan* value);
bool decodeSidebandTelemetryLocationView(const TextPayloadView& payload,
                                         SidebandTelemetryLocation* location);
bool decodeSidebandTelemetryRequestView(const TextPayloadView& payload,
                                        SidebandTelemetryRequest* request);

// Validate the complete list before delivering any borrowed item. Callback
// failure stops traversal; callers must retain the response owner until return.
bool visitPropagationMessageListView(const uint8_t* data, size_t size,
                                     BinItemCallback callback, void* context);
template <typename Callback>
bool visitPropagationMessageListView(const uint8_t* data, size_t size, Callback&& callback)
{
    return visitPropagationMessageListView(
        data, size,
        [](const uint8_t* bytes, size_t count, void* context)
        { return (*static_cast<std::remove_reference_t<Callback>*>(context))(bytes, count); },
        &callback);
}
} // namespace chat::lxmf
