#pragma once
#include <cstddef>
namespace injection
{
extern bool active;
extern size_t calls, fail, live_bytes, peak_bytes;
} // namespace injection
