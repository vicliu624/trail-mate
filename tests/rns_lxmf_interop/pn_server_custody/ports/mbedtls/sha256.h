#pragma once
#include "chat/infra/lxmf/lxmf_postage_sha256.h"
using mbedtls_sha256_context = chat::lxmf::postage::SoftwareSha256::Context;
using HostSha256 = chat::lxmf::postage::SoftwareSha256;
inline void mbedtls_sha256_init(mbedtls_sha256_context* p) { *p = {}; }
inline void mbedtls_sha256_free(mbedtls_sha256_context* p)
{
    p->hash.clear();
    p->bytes = UINT64_MAX;
}
inline int mbedtls_sha256_starts(mbedtls_sha256_context* p, int) { return HostSha256::init(*p) ? 0 : -1; }
inline int mbedtls_sha256_update(mbedtls_sha256_context* p, const uint8_t* b, size_t n) { return HostSha256::update(*p, b, n) ? 0 : -1; }
inline int mbedtls_sha256_finish(mbedtls_sha256_context* p, uint8_t* b) { return HostSha256::finish(*p, b) ? 0 : -1; }
inline void mbedtls_sha256_clone(mbedtls_sha256_context* p, const mbedtls_sha256_context* q) { *p = *q; }
