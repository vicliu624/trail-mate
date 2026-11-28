#pragma once
#include <atomic>
namespace platform::esp::arduino_common::storage
{
inline std::atomic<bool> port_sd_ready{false};
inline bool sd_card_ready() { return port_sd_ready; }
} // namespace platform::esp::arduino_common::storage
