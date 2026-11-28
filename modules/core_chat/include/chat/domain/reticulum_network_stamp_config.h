#pragma once

#include <cstdint>

namespace chat::reticulum
{
// RNS network stamps are distinct from LXMF delivery and PN postage. Integer
// Q8.8 values preserve the wire policy exactly, including fractional costs.
struct NetworkStampConfig
{
    bool checking_enabled = true; // Announce/PR checking; LR enforcement is independent.
    bool enforce_announces = false;
    bool enforce_path_requests = false;
    bool enforce_link_requests = false;
    bool stamp_destinations = false;
    bool stamp_path_requests = false;
    bool stamp_link_requests = true;
    bool always_stamp_link_requests = false;
    uint16_t destination_cost_fp = 23U * 256U + 128U;
    uint16_t destination_value_fp = 25U * 256U;
    uint16_t path_request_cost_fp = 15U * 256U + 205U;
    uint16_t path_request_value_fp = 15U * 256U + 205U;
    uint16_t link_request_cost_fp = 12U * 256U + 128U;

    bool valid() const
    {
        return destination_cost_fp <= 100U * 256U && destination_value_fp <= 100U * 256U &&
               path_request_cost_fp <= 100U * 256U && path_request_value_fp <= 100U * 256U &&
               link_request_cost_fp <= 40U * 256U;
    }
    bool operator==(const NetworkStampConfig& other) const
    {
        return checking_enabled == other.checking_enabled && enforce_announces == other.enforce_announces &&
               enforce_path_requests == other.enforce_path_requests && enforce_link_requests == other.enforce_link_requests &&
               stamp_destinations == other.stamp_destinations && stamp_path_requests == other.stamp_path_requests &&
               stamp_link_requests == other.stamp_link_requests && always_stamp_link_requests == other.always_stamp_link_requests &&
               destination_cost_fp == other.destination_cost_fp && destination_value_fp == other.destination_value_fp &&
               path_request_cost_fp == other.path_request_cost_fp && path_request_value_fp == other.path_request_value_fp &&
               link_request_cost_fp == other.link_request_cost_fp;
    }
    bool operator!=(const NetworkStampConfig& other) const { return !(*this == other); }
};
static_assert(sizeof(NetworkStampConfig) == 18, "Keep network stamp configuration bounded");
} // namespace chat::reticulum
