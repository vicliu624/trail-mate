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
#include "chat/infra/reticulum/network_stamp_math.h"
#include "chat/infra/reticulum/reticulum_wire.h"

namespace chat::reticulum
{
constexpr std::size_t kNetworkDetachedStampSize = 14;
constexpr std::size_t kNetworkAnnounceExtensionSize = 18;
constexpr std::size_t kNetworkStampMaterialCapacity = 96;

struct NetworkStampPolicy
{
    bool enabled = true;
    bool enforce_announces = false;
    bool enforce_path_requests = false;
    bool enforce_link_requests = false;
    uint16_t destination_cost_fp = 23U * 256U + 128U;
    uint16_t path_request_cost_fp = 15U * 256U + 205U;
    uint16_t link_request_cost_fp = 12U * 256U + 128U;
};

enum class NetworkStampStatus : uint8_t
{
    Disabled,
    Missing,
    UnknownFormat,
    Insufficient,
    Valid,
    CryptoFailed
};

struct NetworkStampObservation
{
    NetworkStampStatus status = NetworkStampStatus::Missing;
    const uint8_t* application_data = nullptr;
    std::size_t application_size = 0;
    uint8_t material_hash[32]{};
    uint8_t stamp[kNetworkDetachedStampSize]{};
    uint32_t value_fp = 0;
    uint16_t network_link_cost_fp = 0;
    uint8_t extension_flags = 0;
};

// Only call after verifying the original complete announce signature. Raw
// ParsedAnnounce is unchanged; application_data is a separately admitted view.
// Scratch belongs to the caller and must not alias the packet/view storage.
const char* verifyAnnounceNetworkStamp(const ParsedPacket&, const ParsedAnnounce&, const NetworkStampPolicy&,
                                       NetworkStampObservation&, uint8_t* scratch, std::size_t scratch_size);

struct NetworkPathRequestView
{
    const uint8_t* destination = nullptr;
    const uint8_t* transport_id = nullptr;
    const uint8_t* tag = nullptr;
    const uint8_t* extension = nullptr;
};
// Payload only: callers must first validate the Plain path-control destination
// and packet context. Match Transport's ingress sizes, not its lenient parser.
bool parseNetworkPathRequest(const uint8_t* payload, std::size_t size, NetworkPathRequestView&);
const char* verifyPathRequestNetworkStamp(const NetworkPathRequestView&, const NetworkStampPolicy&,
                                          uint8_t* scratch, std::size_t scratch_size, uint32_t* value_fp = nullptr);
const char* verifyLinkRequestNetworkStamp(const uint8_t destination[16], const uint8_t* payload, std::size_t size,
                                          const NetworkStampPolicy&, uint8_t* scratch, std::size_t scratch_size,
                                          uint32_t* value_fp = nullptr);
} // namespace chat::reticulum

#include "chat/infra/reticulum/network_stamps_inline.h"
