#pragma once
#include <cstddef>
#include <cstdlib>

// Explicit ESP heap and progress-display ports. Resource admission, fallible
// storage, decoding, business acceptance and proof sending remain production.
inline void* heap_caps_malloc(std::size_t size, unsigned) { return std::malloc(size); }
inline void heap_caps_free(void* pointer) { std::free(pointer); }
namespace platform::ui::reticulum_receive
{
inline void begin(const unsigned char*, const unsigned char*, unsigned, unsigned) {}
inline void update(const unsigned char*, unsigned, unsigned) {}
inline void complete(const unsigned char*) {}
} // namespace platform::ui::reticulum_receive
