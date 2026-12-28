/* Numbers modulo 2^255 - 19, for a processor that multiplies 16 bits by 16. libsodium has them in ten signed pieces of 26 and 25 bits; here they
   become one of 256 bits, highest byte first, and field16.S multiplies those. What goes in may be the sum of a few such numbers (each piece below
   2^28), as libsodium's own wants it; what comes out has every piece between 0 and 2^26 or 2^25 (the first may be 19 more). */
#include <stdint.h>

typedef int32_t Field[10];
typedef uint32_t Whole[8]; /* the highest first */

/* to = a * b, or a * a, modulo 2^256 - 38 */
extern void updraft_product16(Whole to, const Whole a, const Whole b);
extern void updraft_square16(Whole to, const Whole a);

enum
{
    kLow26 = 0x3ffffff,
    kLow25 = 0x1ffffff
};

static void toWhole(Whole w, const Field f)
{
    /* eight times 2^255 - 19 more, so nothing is negative */
    uint32_t h0 = (uint32_t)f[0] + 8 * (kLow26 - 18u);
    uint32_t h1 = (uint32_t)f[1] + 8u * kLow25;
    uint32_t h2 = (uint32_t)f[2] + 8u * kLow26;
    uint32_t h3 = (uint32_t)f[3] + 8u * kLow25;
    uint32_t h4 = (uint32_t)f[4] + 8u * kLow26;
    uint32_t h5 = (uint32_t)f[5] + 8u * kLow25;
    uint32_t h6 = (uint32_t)f[6] + 8u * kLow26;
    uint32_t h7 = (uint32_t)f[7] + 8u * kLow25;
    uint32_t h8 = (uint32_t)f[8] + 8u * kLow26;
    uint32_t h9 = (uint32_t)f[9] + 8u * kLow25;
    h0 += 19 * (h9 >> 25);
    h9 &= kLow25;
    h1 += h0 >> 26;
    h0 &= kLow26;
    h2 += h1 >> 25;
    h1 &= kLow25;
    h3 += h2 >> 26;
    h2 &= kLow26;
    h4 += h3 >> 25;
    h3 &= kLow25;
    h5 += h4 >> 26;
    h4 &= kLow26;
    h6 += h5 >> 25;
    h5 &= kLow25;
    h7 += h6 >> 26;
    h6 &= kLow26;
    h8 += h7 >> 25;
    h7 &= kLow25;
    h9 += h8 >> 26;
    h8 &= kLow26; /* it has at most 26 bits, and there is room for them */

    w[7] = h0 | h1 << 26;
    w[6] = h1 >> 6 | h2 << 19;
    w[5] = h2 >> 13 | h3 << 13;
    w[4] = h3 >> 19 | h4 << 6;
    w[3] = h5 | h6 << 25;
    w[2] = h6 >> 7 | h7 << 19;
    w[1] = h7 >> 13 | h8 << 12;
    w[0] = h8 >> 20 | h9 << 6;
}

static void fromWhole(Field h, const Whole w)
{
    const uint32_t top = w[0] >> 6;

    h[0] = (int32_t)((w[7] & kLow26) + 19 * (top >> 25));
    h[1] = (int32_t)((w[7] >> 26 | w[6] << 6) & kLow25);
    h[2] = (int32_t)((w[6] >> 19 | w[5] << 13) & kLow26);
    h[3] = (int32_t)((w[5] >> 13 | w[4] << 19) & kLow25);
    h[4] = (int32_t)(w[4] >> 6);
    h[5] = (int32_t)(w[3] & kLow25);
    h[6] = (int32_t)((w[3] >> 25 | w[2] << 7) & kLow26);
    h[7] = (int32_t)((w[2] >> 19 | w[1] << 13) & kLow25);
    h[8] = (int32_t)((w[1] >> 12 | w[0] << 20) & kLow26);
    h[9] = (int32_t)(top & kLow25);
}

void updraft_fe_mul(Field h, const Field f, const Field g)
{
    Whole a;
    Whole b;
    Whole product;

    toWhole(a, f);
    toWhole(b, g);
    updraft_product16(product, a, b);
    fromWhole(h, product);
}

void updraft_fe_sq(Field h, const Field f)
{
    Whole a;
    Whole product;

    toWhole(a, f);
    updraft_square16(product, a);
    fromWhole(h, product);
}
