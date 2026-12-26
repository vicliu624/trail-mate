#pragma once

#include <algorithm>
#include <new>
#include <type_traits>
#include <vector>

namespace aprs::runtime::detail
{
inline constexpr std::size_t kRetainedRecords = 256;

// Values supplied by the core are owned outside this vector. Growth preserves
// existing records; at the ceiling, retire exactly the oldest record as before.
template <class T>
bool retainNewest(std::vector<T>& records, const T& value)
{
    static_assert(std::is_nothrow_copy_constructible_v<T> && std::is_nothrow_copy_assignable_v<T>);
    if (records.size() > kRetainedRecords) return false;
    if (records.size() == kRetainedRecords) records.erase(records.begin());
    else if (records.size() == records.capacity())
    {
        const auto capacity = std::min(kRetainedRecords, std::max(records.size() + 1, records.capacity() * 2));
        try
        {
            records.reserve(capacity);
        }
        catch (const std::bad_alloc&)
        {
            return false;
        }
    }
    records.push_back(value);
    return true;
}
} // namespace aprs::runtime::detail
