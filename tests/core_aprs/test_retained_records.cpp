#include "radio_aprs/communication_types.h"
#include "retained_records.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#if defined(_MSC_VER)
#include <crtdbg.h>
#endif

namespace
{
std::size_t allocation_calls = 0;
bool fail_record = false;
} // namespace
void* operator new(std::size_t bytes)
{
    if (fail_record && bytes >= sizeof(communication::PositionView))
    {
        fail_record = false;
        throw std::bad_alloc();
    }
    ++allocation_calls;
    if (void* memory = std::malloc(bytes ? bytes : 1)) return memory;
    throw std::bad_alloc();
}
void operator delete(void* pointer) noexcept { std::free(pointer); }
void* operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete[](void* pointer) noexcept { ::operator delete(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { ::operator delete(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { ::operator delete(pointer); }

int main()
{
#if defined(_MSC_VER)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
    using aprs::runtime::detail::retainNewest;
    try
    {
        std::vector<communication::PositionView> records;
        communication::PositionView value;
        for (unsigned i = 0; i < 300; ++i)
        {
            value.latitude = i;
            if (!retainNewest(records, value) || records.capacity() > 256 || records.size() != std::min<std::size_t>(i + 1, 256))
                throw std::runtime_error("retained record growth exceeded its bound");
            if (records.front().latitude != (i < 256 ? 0 : i - 255) || records.back().latitude != i)
                throw std::runtime_error("retained record ordering changed");
        }
        const auto full_calls = allocation_calls;
        for (unsigned i = 300; i < 600; ++i)
        {
            value.latitude = i;
            if (!retainNewest(records, value)) throw std::runtime_error("full record reuse failed");
        }
        if (allocation_calls != full_calls || records.front().latitude != 344) throw std::runtime_error("full record reuse allocated or reordered data");
        // A journal may start at an arbitrary count, not a power of two.
        std::vector<communication::PositionView> restored(193);
        for (unsigned i = 193; i < 300; ++i)
            if (!retainNewest(restored, value) || restored.capacity() > 256) throw std::runtime_error("restored model overgrew the ceiling");
        std::vector<communication::PositionView> small;
        value.latitude = 17;
        fail_record = true;
        if (retainNewest(small, value) || fail_record || !small.empty()) throw std::runtime_error("failed initial allocation mutated records");
        if (!retainNewest(small, value)) throw std::runtime_error("initial allocation did not recover");
        fail_record = true;
        value.latitude = 18;
        if (retainNewest(small, value) || fail_record || small.size() != 1 || small[0].latitude != 17)
            throw std::runtime_error("failed growth did not preserve the existing record");
        if (!retainNewest(small, value) || small.size() != 2) throw std::runtime_error("growth did not recover");
        std::cout << "Retained records: 600 arrivals, newest-256 order, bounded restored growth, full-buffer reuse, allocation failure and recovery passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
