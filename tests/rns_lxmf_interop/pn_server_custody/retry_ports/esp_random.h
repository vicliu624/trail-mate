#pragma once
#include <cstdlib>
#include <openssl/rand.h>
inline void esp_fill_random(void* data, size_t size)
{
    if (RAND_bytes(static_cast<unsigned char*>(data), static_cast<int>(size)) != 1) std::abort();
}
