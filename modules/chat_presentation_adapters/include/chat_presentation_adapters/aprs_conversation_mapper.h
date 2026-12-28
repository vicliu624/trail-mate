#pragma once

#include "radio_aprs/communication_types.h"
#include "ui_presentation/chat/chat_identity.h"

// Pure identity conversion shared by UI adapters and headless receivers.
// Keep both local SSID and addressee in the key used by history.
namespace chat_presentation_adapters::aprs
{
using communication::AprsGroupAddress;
using communication::AprsStationId;
using communication::ConversationKey;
using communication::Protocol;
using ::ui::chat::AprsIdentity;
using ::ui::chat::ChatProtocolKind;
using ::ui::chat::ConversationId;
using ::ui::chat::ConversationKind;

inline bool encodeStation(const AprsStationId& source, AprsIdentity::Station& out)
{
    if (source.callsign.size > source.callsign.bytes.size() || source.ssid > 15) return false;
    out = {};
    for (unsigned i = 0; i < source.callsign.size; ++i)
    {
        const char c = source.callsign.bytes[i];
        if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9')) return false;
        out.callsign[i] = c;
    }
    out.ssid = source.ssid;
    return true;
}

inline AprsStationId decodeStation(const AprsIdentity::Station& value)
{
    AprsStationId station;
    for (char c : value.callsign)
    {
        if (!c) break;
        station.callsign.bytes[station.callsign.size++] = c;
    }
    station.ssid = value.ssid;
    return station;
}

inline ConversationId chatId(const ConversationKey& key)
{
    if (key.local.protocol != Protocol::Aprs || key.peer.protocol != Protocol::Aprs) return {};
    const auto* local = std::get_if<AprsStationId>(&key.local.value);
    AprsIdentity identity{};
    if (!local || !encodeStation(*local, identity.local)) return {};
    ConversationId id;
    id.protocol = ChatProtocolKind::Aprs;
    if (const auto* peer = std::get_if<AprsStationId>(&key.peer.value))
    {
        AprsIdentity::Station station{};
        if (!encodeStation(*peer, station)) return {};
        identity.peer = station;
        id.kind = ConversationKind::DirectPeer;
    }
    else if (const auto* group = std::get_if<AprsGroupAddress>(&key.peer.value))
    {
        const auto& text = group->addressee;
        if (!text.size || text.size > text.bytes.size()) return {};
        for (unsigned i = 0; i < sizeof(identity.addressee); ++i)
        {
            if (i < text.size && !text.bytes[i]) return {};
            identity.addressee[i] = i < text.size ? text.bytes[i] : 0;
        }
        id.kind = ConversationKind::Channel;
    }
    else return {};
    id.aprs = identity;
    return id.isValid() ? id : ConversationId{};
}

inline ConversationKey conversationKey(const ConversationId& id)
{
    if (id.protocol != ChatProtocolKind::Aprs || !id.isValid()) return {};
    ConversationKey key;
    key.local = {Protocol::Aprs, decodeStation(id.aprs.local)};
    if (id.kind == ConversationKind::DirectPeer)
        key.peer = {Protocol::Aprs, decodeStation(id.aprs.peer)};
    else
    {
        AprsGroupAddress group;
        for (char c : id.aprs.addressee)
        {
            if (!c) break;
            group.addressee.bytes[group.addressee.size++] = c;
        }
        key.peer = {Protocol::Aprs, group};
    }
    return chatId(key) == id ? key : ConversationKey{};
}
} // namespace chat_presentation_adapters::aprs
