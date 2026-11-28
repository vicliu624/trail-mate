#pragma once

#include "chat/domain/reticulum_network_stamp_config.h"
#include "chat/infra/reticulum/network_stamp_ingress.h"

namespace chat::reticulum
{
inline NetworkStampIngressOptions networkStampIngressOptions(const NetworkStampConfig& config)
{
    NetworkStampIngressOptions options;
    options.policy.enabled = config.checking_enabled;
    options.policy.enforce_announces = config.enforce_announces;
    options.policy.enforce_path_requests = config.enforce_path_requests;
    options.policy.enforce_link_requests = config.enforce_link_requests;
    options.policy.destination_cost_fp = config.destination_cost_fp;
    options.policy.path_request_cost_fp = config.path_request_cost_fp;
    options.policy.link_request_cost_fp = config.link_request_cost_fp;
    return options;
}
} // namespace chat::reticulum
