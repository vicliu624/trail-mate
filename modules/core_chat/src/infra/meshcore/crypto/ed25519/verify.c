#include "ed_25519.h"
#include "ge.h"
#include "sc.h"
#include "sha512.h"

static int consttime_equal(const unsigned char* x, const unsigned char* y)
{
    unsigned char r = 0;

    r = x[0] ^ y[0];
#define F(i) r |= x[i] ^ y[i]
    F(1);
    F(2);
    F(3);
    F(4);
    F(5);
    F(6);
    F(7);
    F(8);
    F(9);
    F(10);
    F(11);
    F(12);
    F(13);
    F(14);
    F(15);
    F(16);
    F(17);
    F(18);
    F(19);
    F(20);
    F(21);
    F(22);
    F(23);
    F(24);
    F(25);
    F(26);
    F(27);
    F(28);
    F(29);
    F(30);
    F(31);
#undef F

    return !r;
}

int ed25519_verify(const unsigned char* signature, const unsigned char* message, size_t message_len, const unsigned char* public_key)
{
    unsigned char h[64];
    unsigned char checker[32];
    sha512_context hash;
    ge_p3 A;
    ge_p2 R;

    /* Trail Mate alteration: RFC 8032 requires S < L, not just S < 2^253.
     * Unsigned subtraction propagates a borrow in a fixed 32-iteration loop.
     * Each subtraction is in [-256,255] modulo 2^32; bit 31 is the borrow.
     * Signature bytes are public, and no secret-dependent structure changes. */
    static const unsigned char order[32] = {
        0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58,
        0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10};
    uint32_t borrow = 0;
    size_t i;
    for (i = 0; i < 32; ++i)
    {
        borrow = ((uint32_t)signature[32 + i] - order[i] - borrow) >> 31;
    }
    if (!borrow)
    {
        return 0;
    }

    if (ge_frombytes_negate_vartime(&A, public_key) != 0)
    {
        return 0;
    }

    sha512_init(&hash);
    sha512_update(&hash, signature, 32);
    sha512_update(&hash, public_key, 32);
    sha512_update(&hash, message, message_len);
    sha512_final(&hash, h);

    sc_reduce(h);
    ge_double_scalarmult_vartime(&R, h, &A, signature + 32);
    ge_tobytes(checker, &R);

    if (!consttime_equal(checker, signature))
    {
        return 0;
    }

    return 1;
}
