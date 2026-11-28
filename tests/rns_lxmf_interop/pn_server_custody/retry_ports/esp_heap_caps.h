#pragma once
#include <cstdlib>
constexpr unsigned MALLOC_CAP_INTERNAL = 1, MALLOC_CAP_8BIT = 2, MALLOC_CAP_SPIRAM = 4;
inline size_t heap_caps_get_free_size(unsigned) { return 1024U * 1024U; }
inline void* heap_caps_malloc(size_t size, unsigned) { return std::malloc(size); }
inline void heap_caps_free(void* value) { std::free(value); }
