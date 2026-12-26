#pragma once
#include "radio_aprs/communication_types.h"
#include <cstdio>
#include <limits>
#include <string>

namespace ui::aprs_runtime
{
// The UI supplies the shared locale runtime. Keeping the calculation independent
// of LVGL also lets host tests cover clock qualification and counter wrapping.
template <class Translate>
const char* receivedBearer(const communication::Provenance& source, Translate tr)
{
    return source.domain == communication::IngressDomain::Radio ? tr("APRS RF") : source.domain == communication::IngressDomain::Internet ? tr("APRS Internet")
                                                                              : source.domain == communication::IngressDomain::Local      ? tr("APRS Local")
                                                                                                                                          : tr("APRS source unknown");
}
template <class Translate, class Format>
std::string receivedAge(std::uint64_t seconds, bool valid, Translate tr, Format format)
{
    if (!valid) return tr("time unknown");
    if (!seconds) return tr("just now");
    if (seconds < 60) return format("%us ago", static_cast<unsigned>(seconds));
    if (seconds < 3600) return format("%um ago", static_cast<unsigned>(seconds / 60));
    if (seconds < 86400) return format("%uh ago", static_cast<unsigned>(seconds / 3600));
    if (seconds / 86400 > std::numeric_limits<unsigned>::max()) return tr("time unknown");
    return format("%ud ago", static_cast<unsigned>(seconds / 86400));
}
template <class Translate, class Format>
std::string receivedSummary(const communication::Provenance& source, std::uint32_t now, bool show_age,
                            Translate tr, Format format)
{
    const char* bearer = receivedBearer(source, tr);
    if (!show_age) return bearer;
    const auto elapsed = static_cast<std::uint32_t>(now - source.observed_at_ms);
    // No trustworthy age can be inferred from an unqualified or future sample.
    // Unsigned subtraction accepts one counter wrap within the half-range.
    const auto age = receivedAge(elapsed / 1000, source.boot_id && elapsed < 0x80000000u, tr, format);
    return format("Received %s / %s", age.c_str(), bearer);
}
template <class Translate, class Format>
std::string receivedEpochSummary(const communication::Provenance& source, std::uint64_t now, bool show_age,
                                 Translate tr, Format format)
{
    const char* bearer = receivedBearer(source, tr);
    if (!show_age) return bearer;
    const bool valid = source.has_epoch && now >= source.epoch_seconds;
    const auto age = receivedAge(valid ? now - source.epoch_seconds : 0, valid, tr, format);
    return format("Received %s / %s", age.c_str(), bearer);
}
inline std::string receivedSummary(const communication::Provenance& source, std::uint32_t now, bool show_age = true)
{
    return receivedSummary(
        source, now, show_age, [](const char* english)
        { return english; },
        [](const char* pattern, auto... args)
        {
            const int size = std::snprintf(nullptr, 0, pattern, args...);
            if (size < 0) return std::string();
            std::string result(static_cast<std::size_t>(size), '\0');
            std::snprintf(result.data(), result.size() + 1, pattern, args...);
            return result;
        });
}
} // namespace ui::aprs_runtime
