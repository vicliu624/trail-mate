#pragma once

#include "chat/runtime/self_identity_policy.h"
#include <cstring>

namespace chat::runtime
{
// Presentation defaults are derived, never written into the user's raw config.
// A nonempty configured name remains the user's name, including UTF-8 bytes.
inline void resolveDeviceUserInfo(NodeId node_id, const char* configured_long,
                                  const char* configured_short,
                                  char* out_long, size_t long_len,
                                  char* out_short, size_t short_len)
{
    SelfIdentityInput input{};
    input.node_id = node_id;
    input.configured_long_name = configured_long;
    input.configured_short_name = configured_short;
    input.fallback_long_prefix = "TM";
    input.fallback_ble_prefix = "TrailMate";
    input.allow_short_hex_fallback = true;
    EffectiveSelfIdentity effective{};
    (void)resolveEffectiveSelfIdentity(input, &effective);
    const auto copy = [](char* out, size_t length, const char* value)
    {
        if (!out || !length) return;
        std::strncpy(out, value, length - 1);
        out[length - 1] = '\0';
    };
    copy(out_long, long_len, configured_long && configured_long[0] ? configured_long : effective.long_name);
    copy(out_short, short_len, configured_short && configured_short[0] ? configured_short : effective.short_name);
}

struct UserInfoView
{
    const char* long_name;
    const char* short_name;
};

// Reticulum's announcement builder applies its own Anonymous Peer fallback to
// empty raw names. Derived device labels must not become protocol custom names.
inline UserInfoView userInfoForProtocol(MeshProtocol protocol,
                                        const char* configured_long, const char* configured_short,
                                        const char* effective_long, const char* effective_short)
{
    if (protocol == MeshProtocol::Reticulum)
        return {configured_long ? configured_long : "", configured_short ? configured_short : ""};
    return {effective_long, effective_short};
}
} // namespace chat::runtime
