#pragma once

#include <cstdint>

namespace communication::business
{
// Passive observations can also arrive from a team roster or APRS.
// ScanNeighbors is an active solicitation, including on Meshtastic.
enum class DiscoveryIntent : std::uint8_t
{
    Passive,
    RequestPeerInfo,
    BroadcastIdentity,
    ScanNeighbors,
    AdvertiseLocal,
    AdvertiseFlood
};

class DiscoveryCapabilities
{
  public:
    static constexpr DiscoveryCapabilities passiveOnly()
    {
        DiscoveryCapabilities result;
        result.enable(DiscoveryIntent::Passive);
        return result;
    }

    constexpr void enable(DiscoveryIntent intent) { mask_ |= intentMask(intent); }
    constexpr bool supports(DiscoveryIntent intent) const { return (mask_ & intentMask(intent)) != 0; }
    constexpr bool transmits(DiscoveryIntent intent) const { return supports(intent) && intent != DiscoveryIntent::Passive; }
    constexpr bool requiresTarget(DiscoveryIntent intent) const { return supports(intent) && intent == DiscoveryIntent::RequestPeerInfo; }

  private:
    static constexpr std::uint8_t intentMask(DiscoveryIntent intent)
    {
        const auto index = static_cast<std::uint8_t>(intent);
        return index <= static_cast<std::uint8_t>(DiscoveryIntent::AdvertiseFlood) ? static_cast<std::uint8_t>(1U << index) : 0;
    }
    std::uint8_t mask_ = 0;
};
} // namespace communication::business
