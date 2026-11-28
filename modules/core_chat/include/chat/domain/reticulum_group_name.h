#pragma once
#include "chat/domain/chat_types.h"
#include <cstddef>
#include <cstdint>

namespace chat
{
inline bool validReticulumGroupName(const char* name)
{
    if (!name || !*name) return false;
    const auto* bytes = reinterpret_cast<const uint8_t*>(name);
    constexpr size_t limit = kReticulumGroupNameMaxLen - 1;
    for (size_t at = 0; bytes[at];)
    {
        if (at >= limit) return false;
        const auto first = bytes[at];
        const size_t width = first < 0x80 ? 1 : first >= 0xc2 && first <= 0xdf ? 2
                                            : first >= 0xe0 && first <= 0xef   ? 3
                                            : first >= 0xf0 && first <= 0xf4   ? 4
                                                                               : 0;
        if (!width || width > limit - at) return false;
        for (size_t index = 1; index < width; ++index)
            if ((bytes[at + index] & 0xc0) != 0x80) return false;
        if ((first == 0xe0 && bytes[at + 1] < 0xa0) || (first == 0xed && bytes[at + 1] >= 0xa0) ||
            (first == 0xf0 && bytes[at + 1] < 0x90) || (first == 0xf4 && bytes[at + 1] >= 0x90)) return false;
        at += width;
    }
    return true;
}
} // namespace chat
