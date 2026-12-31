#pragma once
#include "hostlink/management_envelope.h"
namespace hostlink::chat_runtime
{
inline bool submitting = false;
inline bool chat_enabled = false;
inline bool history_enabled = false;
inline bool supported() { return chat_enabled; }
inline bool teamHistorySupported() { return history_enabled; }
inline bool busy() { return submitting; }
inline management::Status process(const management::EnvelopeView&, uint16_t, uint8_t*, size_t, size_t&, bool&)
{
    return management::Status::Unsupported;
}
inline void advance(uint8_t*, size_t, bool) {}
} // namespace hostlink::chat_runtime
