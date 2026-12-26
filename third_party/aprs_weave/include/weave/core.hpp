#pragma once
#include <string_view>

// Narrow compatibility surface for the vendored protocol encoder. The original
// core.hpp also contains Core2 panel/gamepad/bootstrap helpers, not imported.
namespace weave
{
constexpr bool valid_message(std::string_view text)
{
    if (text.empty() || text.size() > 67) return false;
    for (unsigned char c : text)
        if (c < 32 || c > 126 || c == '|' || c == '~' || c == '{') return false;
    return true;
}
} // namespace weave
