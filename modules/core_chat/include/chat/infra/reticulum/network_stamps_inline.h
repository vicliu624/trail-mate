/*
 * Reticulum License - RNS/LXMF-derived portions.
 * Derived from https://github.com/markqvist/Reticulum
 * Copyright (c) 2016-2026 Mark Qvist (Reticulum-derived portions).
 * Full license: LICENSES/Reticulum-Derivatives.txt.
 * Original notices: LICENSES/Reticulum-RNS.txt and LICENSES/Reticulum-LXMF.txt.
 * Other contributions retain their applicable terms; see LICENSE.
 * Component scope: docs/licensing/reticulum-sources.csv.
 */

#pragma once
#include "chat/infra/reticulum/network_stamps.h"
#include <cstring>

namespace chat::reticulum
{
namespace network_stamp_detail
{
inline bool validPolicy(const NetworkStampPolicy& policy)
{
    return policy.destination_cost_fp <= kNetworkStampMaximumCostFp &&
           policy.path_request_cost_fp <= kNetworkStampMaximumCostFp &&
           policy.link_request_cost_fp <= kNetworkLinkMaximumCostFp;
}
inline bool product(const uint8_t* material, std::size_t size, const uint8_t* stamp, std::size_t stamp_size,
                    uint16_t cost_fp, uint32_t& value_fp, bool& accepted)
{
    uint8_t hash[32];
    if (!fullHashJoined(material, size, stamp, stamp_size, hash)) return false;
    value_fp = networkStampHashValueFp(hash);
    accepted = networkStampHashMeetsCost(hash, cost_fp);
    return true;
}
} // namespace network_stamp_detail

inline const char* verifyAnnounceNetworkStamp(const ParsedPacket& packet, const ParsedAnnounce& announce,
                                              const NetworkStampPolicy& policy, NetworkStampObservation& observation,
                                              uint8_t* scratch, std::size_t scratch_size)
{
    observation = {};
    observation.application_data = announce.app_data;
    observation.application_size = announce.app_data_len;
    if (!packet.valid || !packet.destination_hash || !announce.valid || !announce.public_key || !announce.name_hash ||
        (!announce.app_data && announce.app_data_len)) return "invalid_network_announce";
    if (!policy.enabled)
    {
        observation.status = NetworkStampStatus::Disabled;
        return nullptr;
    }
    if (!network_stamp_detail::validPolicy(policy)) return "invalid_network_stamp_policy";
    if (announce.app_data_len < kNetworkAnnounceExtensionSize ||
        announce.app_data[announce.app_data_len - kNetworkAnnounceExtensionSize] != 0xc1)
        return policy.enforce_announces ? "network_announce_stamp_missing" : nullptr;
    const uint8_t* extension = announce.app_data + announce.app_data_len - kNetworkAnnounceExtensionSize;
    const uint8_t anchor = extension[17];
    const uint16_t cost_fp = uint16_t(anchor & 0x7fU) * 256U + extension[16];
    if ((anchor & 0x80U) || cost_fp > kNetworkStampMaximumCostFp)
    {
        observation.status = NetworkStampStatus::UnknownFormat;
        return policy.enforce_announces ? "network_announce_stamp_format" : nullptr;
    }
    if (!scratch || scratch_size < 90) return "network_stamp_scratch_short";
    std::memcpy(scratch, packet.destination_hash, 16);
    std::memcpy(scratch + 16, announce.public_key, 64);
    std::memcpy(scratch + 80, announce.name_hash, 10);
    bool accepted = false;
    if (!network_stamp_detail::product(scratch, 90, extension + 2, kNetworkDetachedStampSize,
                                       policy.destination_cost_fp, observation.value_fp, accepted))
    {
        observation.status = NetworkStampStatus::CryptoFailed;
        return "network_stamp_crypto_failed";
    }
    if (!accepted)
    {
        observation.status = NetworkStampStatus::Insufficient;
        return policy.enforce_announces ? "network_announce_stamp_insufficient" : nullptr;
    }
    if (!fullHashJoined(scratch, 90, nullptr, 0, observation.material_hash))
    {
        observation.status = NetworkStampStatus::CryptoFailed;
        return "network_stamp_crypto_failed";
    }
    observation.status = NetworkStampStatus::Valid;
    observation.application_size -= kNetworkAnnounceExtensionSize;
    observation.network_link_cost_fp = cost_fp;
    observation.extension_flags = extension[1];
    std::memcpy(observation.stamp, extension + 2, kNetworkDetachedStampSize);
    return nullptr;
}

inline bool parseNetworkPathRequest(const uint8_t* payload, std::size_t size, NetworkPathRequestView& view)
{
    view = {};
    if (!payload || (size != 32 && size != 48 && size != 64)) return false;
    view.destination = payload;
    view.transport_id = size >= 48 ? payload + 16 : nullptr;
    view.tag = size >= 48 ? payload + 32 : payload + 16;
    view.extension = size == 64 ? payload + 48 : nullptr;
    return true;
}
inline const char* verifyPathRequestNetworkStamp(const NetworkPathRequestView& view, const NetworkStampPolicy& policy,
                                                 uint8_t* scratch, std::size_t scratch_size, uint32_t* value_fp)
{
    if (value_fp) *value_fp = 0;
    if (!view.destination || !view.tag) return "invalid_network_path_request";
    if (!policy.enabled) return nullptr;
    if (!network_stamp_detail::validPolicy(policy)) return "invalid_network_stamp_policy";
    if (!view.extension || view.extension[0] != 0xc1)
        return policy.enforce_path_requests ? "network_path_stamp_missing" : nullptr;
    if (!scratch || scratch_size < 32) return "network_stamp_scratch_short";
    std::memcpy(scratch, view.destination, 16);
    std::memcpy(scratch + 16, view.tag, 16);
    uint32_t value = 0;
    bool accepted = false;
    if (!network_stamp_detail::product(scratch, 32, view.extension + 2, kNetworkDetachedStampSize, policy.path_request_cost_fp, value, accepted))
        return "network_stamp_crypto_failed";
    if (value_fp) *value_fp = value;
    return accepted || !policy.enforce_path_requests ? nullptr : "network_path_stamp_insufficient";
}
inline const char* verifyLinkRequestNetworkStamp(const uint8_t destination[16], const uint8_t* payload, std::size_t size,
                                                 const NetworkStampPolicy& policy, uint8_t* scratch, std::size_t scratch_size,
                                                 uint32_t* value_fp)
{
    if (value_fp) *value_fp = 0;
    if (!destination || !payload || (size != 64 && size != 67)) return "invalid_network_link_request";
    if (!policy.enabled) return nullptr;
    if (!network_stamp_detail::validPolicy(policy)) return "invalid_network_stamp_policy";
    if (!scratch || scratch_size < 48) return "network_stamp_scratch_short";
    std::memcpy(scratch, destination, 16);
    std::memcpy(scratch + 16, payload + 32, 32);
    uint32_t value = 0;
    bool accepted = false;
    if (!network_stamp_detail::product(scratch, 48, payload, 32, policy.link_request_cost_fp, value, accepted)) return "network_stamp_crypto_failed";
    if (value_fp) *value_fp = value;
    return accepted || !policy.enforce_link_requests ? nullptr : "network_link_stamp_insufficient";
}
} // namespace chat::reticulum
