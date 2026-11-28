/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/LXMF
 * Copyright (c) 2020-2026 Mark Qvist (LXMF-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

#include "chat/infra/lxmf/lxmf_payload_view.h"
#include "chat/infra/lxmf/lxmf_msgpack.h"
#include <array>

namespace chat::lxmf
{
namespace
{
// Structural traversal is iterative and allocates no map metadata. Callers
// establish semantic map/key validity once with msgpack::Reader first.
bool objectSize(ByteSpan bytes, size_t& consumed)
{
    std::array<uint64_t, msgpack::kMaxDepth + 1> pending{};
    unsigned depth = 0;
    size_t offset = 0;
    pending[0] = 1;
    for (;;)
    {
        if (!pending[depth])
        {
            if (!depth)
            {
                consumed = offset;
                return true;
            }
            --depth;
            continue;
        }
        --pending[depth];
        msgpack::Reader reader(bytes.data + offset, bytes.size - offset);
        const int tag = reader.peek();
        if (tag < 0) return false;
        uint32_t count = 0;
        uint64_t children = 0;
        if ((tag & 0xf0) == 0x80 || tag == 0xde || tag == 0xdf)
        {
            if (!reader.map(count)) return false;
            children = uint64_t{count} * 2;
        }
        else if ((tag & 0xf0) == 0x90 || tag == 0xdc || tag == 0xdd)
        {
            if (!reader.array(count)) return false;
            children = count;
        }
        else if ((tag & 0xe0) == 0xa0 || (tag >= 0xc4 && tag <= 0xc6) ||
                 (tag >= 0xd9 && tag <= 0xdb))
        {
            const uint8_t* bytes = nullptr;
            size_t length = 0;
            if (!reader.binary(bytes, length)) return false;
        }
        else if (tag <= 0x7f || tag >= 0xe0 || (tag >= 0xca && tag <= 0xd3))
        {
            double number = 0;
            if (!reader.number(number)) return false;
        }
        else
        {
            size_t extent = 1;
            if ((tag >= 0xc7 && tag <= 0xc9) || (tag >= 0xd4 && tag <= 0xd8))
            {
                uint64_t length = 0;
                if (tag >= 0xd4) length = 1U << (tag - 0xd4);
                else
                {
                    const size_t width = 1U << (tag - 0xc7);
                    if (bytes.size - offset - 1 < width) return false;
                    for (size_t index = 0; index < width; ++index)
                        length = (length << 8) | bytes.data[offset + 1 + index];
                    extent += width;
                }
                if (length > bytes.size - offset - extent || bytes.size - offset - extent - length < 1) return false;
                extent += static_cast<size_t>(length) + 1;
            }
            else if (tag != 0xc0 && tag != 0xc2 && tag != 0xc3) return false;
            offset += extent;
        }
        offset += reader.position();
        if (children)
        {
            if (depth >= msgpack::kMaxDepth) return false;
            pending[++depth] = children;
        }
    }
}

bool takeObject(ByteSpan bytes, size_t& offset, ByteSpan& output)
{
    if (offset > bytes.size) return false;
    size_t consumed = 0;
    if (!objectSize({bytes.data + offset, bytes.size - offset}, consumed)) return false;
    output = {bytes.data + offset, consumed};
    offset += consumed;
    return true;
}

bool readBytes(ByteSpan encoded, ByteSpan& output)
{
    msgpack::Reader reader(encoded.data, encoded.size);
    return reader.binary(output.data, output.size) && reader.finished();
}

uint32_t big32(const uint8_t* bytes)
{
    return (uint32_t{bytes[0]} << 24) | (uint32_t{bytes[1]} << 16) |
           (uint32_t{bytes[2]} << 8) | bytes[3];
}

bool uint32(msgpack::Reader& reader, uint32_t& output)
{
    uint64_t value = 0;
    if (!reader.unsignedInteger(value) || value > UINT32_MAX) return false;
    output = static_cast<uint32_t>(value);
    return true;
}
} // namespace

FieldViewIterator::FieldViewIterator(const TextPayloadView& payload)
    : fields_(payload.encoded_fields), remaining_(payload.field_count)
{
}

bool FieldViewIterator::next(FieldView& field)
{
    field = {};
    if (!remaining_ || !takeObject(fields_, offset_, field.encoded_key) ||
        !takeObject(fields_, offset_, field.encoded_value)) return false;
    msgpack::Reader key(field.encoded_key.data, field.encoded_key.size);
    field.numeric_key = key.fieldKey(field.key) && key.finished();
    --remaining_;
    return true;
}

bool unpackTextPayloadView(const uint8_t* data, size_t size, TextPayloadView* output,
                           const msgpack::Reader::MemoryPolicy* memory)
{
    if (!output) return false;
    *output = {};
    if (!data || size > msgpack::kMaxPayloadBytes) return false;
    msgpack::Reader validation(data, size, memory);
    if (!validation.skip() || !validation.finished()) return false;
    TextPayloadView view;
    msgpack::Reader reader(data, size);
    uint32_t count = 0;
    if (!reader.array(count) || count < 4 || !reader.number(view.timestamp) ||
        !reader.binary(view.title.data, view.title.size) ||
        !reader.binary(view.content.data, view.content.size) ||
        !reader.map(view.field_count)) return false;
    const size_t fields_start = reader.position();
    size_t offset = fields_start;
    ByteSpan ignored;
    for (uint32_t index = 0; index < view.field_count; ++index)
        if (!takeObject({data, size}, offset, ignored) || !takeObject({data, size}, offset, ignored)) return false;
    view.encoded_fields = {data + fields_start, offset - fields_start};
    if (count > 4)
    {
        ByteSpan encoded;
        if (!takeObject({data, size}, offset, encoded)) return false;
        if (encoded.size != 1 || encoded.data[0] != 0xc0)
        {
            if (!readBytes(encoded, view.stamp)) return false;
            view.has_stamp = true;
        }
    }
    for (uint32_t index = 5; index < count; ++index)
        if (!takeObject({data, size}, offset, ignored)) return false;
    if (offset != size) return false;
    FieldViewIterator fields(view);
    FieldView field;
    while (fields.next(field))
    {
        if (!field.numeric_key) continue;
        if ((field.key == kFieldCustomType && field.encoded_value.size > 258) ||
            (field.key == kFieldCustomData && field.encoded_value.size > 8195)) return false;
    }
    if (!fields.finished()) return false;
    *output = view;
    return true;
}

CustomDataResult extractCustomDataView(const TextPayloadView& payload,
                                       ByteSpan* type, ByteSpan* data)
{
    if (!type || !data) return CustomDataResult::Invalid;
    *type = {};
    *data = {};
    ByteSpan encoded_type, encoded_data;
    FieldViewIterator iterator(payload);
    FieldView field;
    while (iterator.next(field))
    {
        if (!field.numeric_key) continue;
        if (field.key == kFieldCustomType)
        {
            if (encoded_type.data) return CustomDataResult::Invalid;
            encoded_type = field.encoded_value;
        }
        if (field.key == kFieldCustomData)
        {
            if (encoded_data.data) return CustomDataResult::Invalid;
            encoded_data = field.encoded_value;
        }
    }
    if (!iterator.finished()) return CustomDataResult::Invalid;
    if (!encoded_type.data && !encoded_data.data) return CustomDataResult::NotCustom;
    if (!encoded_type.data || !encoded_data.data) return CustomDataResult::Invalid;
    const int type_tag = encoded_type.data[0], data_tag = encoded_data.data[0];
    ByteSpan decoded_type, decoded_data;
    if (!((type_tag & 0xe0) == 0xa0 || type_tag == 0xd9 || type_tag == 0xda) ||
        !(data_tag == 0xc4 || data_tag == 0xc5) || !readBytes(encoded_type, decoded_type) ||
        !readBytes(encoded_data, decoded_data) || !decoded_type.size ||
        decoded_type.size > 96 || decoded_data.size > 8192) return CustomDataResult::Invalid;
    *type = decoded_type;
    *data = decoded_data;
    return CustomDataResult::Valid;
}

bool findFieldView(const TextPayloadView& payload, uint32_t key, ByteSpan* value)
{
    if (!value) return false;
    *value = {};
    FieldViewIterator iterator(payload);
    FieldView field;
    while (iterator.next(field))
        if (field.numeric_key && field.key == key)
        {
            *value = field.encoded_value;
            return true;
        }
    return false;
}

bool decodeSidebandTelemetryLocationView(const TextPayloadView& payload,
                                         SidebandTelemetryLocation* location)
{
    if (!location) return false;
    *location = {};
    ByteSpan encoded, packed;
    if (!findFieldView(payload, kFieldTelemetry, &encoded) || !readBytes(encoded, packed) || !packed.size) return false;
    msgpack::Reader reader(packed.data, packed.size);
    uint32_t sensors = 0;
    if (!reader.map(sensors)) return false;
    size_t offset = reader.position();
    for (uint32_t index = 0; index < sensors; ++index)
    {
        ByteSpan key, value;
        if (!takeObject(packed, offset, key) || !takeObject(packed, offset, value)) return false;
        msgpack::Reader key_reader(key.data, key.size);
        uint32_t sensor = 0;
        if (!uint32(key_reader, sensor) || sensor != 2) continue;
        msgpack::Reader values(value.data, value.size);
        uint32_t count = 0;
        ByteSpan latitude, longitude, altitude, speed, bearing, accuracy;
        SidebandTelemetryLocation decoded;
        if (!values.array(count) || count < 7 ||
            !values.binary(latitude.data, latitude.size) || latitude.size != 4 ||
            !values.binary(longitude.data, longitude.size) || longitude.size != 4 ||
            !values.binary(altitude.data, altitude.size) || altitude.size != 4 ||
            !values.binary(speed.data, speed.size) || speed.size != 4 ||
            !values.binary(bearing.data, bearing.size) || bearing.size != 4 ||
            !values.binary(accuracy.data, accuracy.size) || accuracy.size != 2 ||
            !uint32(values, decoded.timestamp)) return false;
        decoded.latitude_e6 = static_cast<int32_t>(big32(latitude.data));
        decoded.longitude_e6 = static_cast<int32_t>(big32(longitude.data));
        decoded.altitude_cm = static_cast<int32_t>(big32(altitude.data));
        decoded.accuracy_cm = (uint32_t{accuracy.data[0]} << 8) | accuracy.data[1];
        decoded.valid = decoded.latitude_e6 >= -90000000 && decoded.latitude_e6 <= 90000000 &&
                        decoded.longitude_e6 >= -180000000 && decoded.longitude_e6 <= 180000000;
        if (!decoded.valid) return false;
        *location = decoded;
        return true;
    }
    return false;
}

bool decodeSidebandTelemetryRequestView(const TextPayloadView& payload,
                                        SidebandTelemetryRequest* request)
{
    if (!request) return false;
    *request = {};
    ByteSpan encoded;
    if (!findFieldView(payload, kFieldCommands, &encoded)) return false;
    msgpack::Reader reader(encoded.data, encoded.size);
    uint32_t commands = 0;
    if (!reader.array(commands)) return false;
    size_t offset = reader.position();
    for (uint32_t index = 0; index < commands; ++index)
    {
        ByteSpan command;
        if (!takeObject(encoded, offset, command)) return false;
        msgpack::Reader map(command.data, command.size);
        uint32_t entries = 0;
        if (!map.map(entries)) return false;
        size_t entry_offset = map.position();
        for (uint32_t entry = 0; entry < entries; ++entry)
        {
            ByteSpan key, value;
            if (!takeObject(command, entry_offset, key) || !takeObject(command, entry_offset, value)) return false;
            msgpack::Reader key_reader(key.data, key.size);
            uint32_t id = 0;
            if (!uint32(key_reader, id)) return false;
            if (id != 1) continue;
            msgpack::Reader item(value.data, value.size);
            SidebandTelemetryRequest decoded;
            const int tag = item.peek();
            if ((tag & 0xf0) == 0x90 || tag == 0xdc || tag == 0xdd)
            {
                uint32_t count = 0;
                if (!item.array(count) || !count || !uint32(item, decoded.timebase)) return false;
                if (count >= 2)
                {
                    const int boolean = item.peek();
                    if (boolean != 0xc2 && boolean != 0xc3) return false;
                    decoded.collector_request = boolean == 0xc3;
                }
            }
            else if (!uint32(item, decoded.timebase)) return false;
            decoded.valid = true;
            *request = decoded;
            return true;
        }
    }
    return false;
}

bool visitPropagationMessageListView(const uint8_t* data, size_t size,
                                     BinItemCallback callback, void* context)
{
    if (!data || !callback || size > msgpack::kMaxPayloadBytes) return false;
    msgpack::Reader reader(data, size);
    uint32_t count = 0;
    if (!reader.array(count) || count > 64) return false;
    const auto items = reader;
    // Message lists contain binary/str only; no semantic map allocations.
    for (uint32_t index = 0; index < count; ++index)
    {
        ByteSpan item;
        if (!reader.binary(item.data, item.size)) return false;
    }
    if (!reader.finished()) return false;
    reader = items;
    for (uint32_t index = 0; index < count; ++index)
    {
        ByteSpan item;
        if (!reader.binary(item.data, item.size) || !callback(item.data, item.size, context)) return false;
    }
    return true;
}
} // namespace chat::lxmf
