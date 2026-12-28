/* The multiplications in libs/legacy/cross/m68k against plain ones, and what libsodium makes with them against the examples of RFC 8032 and RFC 7748.
   Runs on an emulated 68000 without a system (check_arithmetic.py), which refuses what only later processors know. */
#include <sodium.h>
#include <stdint.h>
#include <string.h>

typedef int32_t Field[10];
void updraft_fe_mul(Field h, const Field f, const Field g);
void updraft_fe_sq(Field h, const Field f);

static void put(const char* s)
{
    while (*s)
    {
        *(volatile uint32_t*)0xff008000 = (unsigned char)*s++;
    }
}

static void leave(const char* how)
{
    put(how);
    *(volatile uint32_t*)0xff009004 = 2;

    for (;;)
    {
    }
}

void trapped(void)
{
    leave("wrong: an exception\n");
}

/* libsodium names these, and nothing here comes to them */
void abort(void)
{
    leave("wrong: abort\n");

    for (;;)
    {
    }
}

void* malloc(size_t n)
{
    (void)n;
    return 0;
}

void free(void* p)
{
    (void)p;
}

void __assert_func(const char* a, int b, const char* c, const char* d)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    abort();
}

static uint32_t s_random = 2463534242u;

static uint32_t any(void)
{
    s_random ^= s_random << 13;
    s_random ^= s_random >> 17;
    s_random ^= s_random << 5;
    return s_random;
}

static int bits(int i)
{
    return i & 1 ? 25 : 26;
}

static void carry(int64_t* t)
{
    int64_t c = 0;

    for (int i = 0; i < 10; ++i)
    {
        t[i] += c;
        c = t[i] >> bits(i);
        t[i] -= c << bits(i);
    }

    t[0] += 19 * c;
}

static void plain(Field h, const Field f, const Field g)
{
    int64_t t[20] = { 0 };

    for (int i = 0; i < 10; ++i)
    {
        for (int j = 0; j < 10; ++j)
        {
            t[i + j] += (int64_t)f[i] * g[j] * (i & j & 1 ? 2 : 1);
        }
    }

    for (int i = 0; i < 10; ++i)
    {
        t[i] += 19 * t[i + 10];
    }

    for (int i = 0; i < 3; ++i)
    {
        carry(t);
    }

    for (int i = 0; i < 10; ++i)
    {
        h[i] = (int32_t)t[i];
    }
}

/* the one way to write a number, below 2^255 - 19 */
static void only(Field h)
{
    int64_t t[10];
    int64_t q;

    for (int i = 0; i < 10; ++i)
    {
        t[i] = h[i];
    }

    for (int i = 0; i < 3; ++i)
    {
        carry(t);
    }

    q = (t[0] + 19) >> 26;

    for (int i = 1; i < 10; ++i)
    {
        q = (t[i] + q) >> bits(i);
    }

    t[0] += 19 * q;
    q = 0;

    for (int i = 0; i < 10; ++i)
    {
        t[i] += q;
        q = t[i] >> bits(i);
        h[i] = (int32_t)(t[i] - (q << bits(i)));
    }
}

static int32_t piece(int kind, int i)
{
    const int32_t most = (1 << bits(i)) - 1;
    const int32_t large = 3 << (bits(i) - 1);
    const int32_t more = large + (1 << (bits(i) - 3));
    switch (kind)
    {
    case 0:
        return (int32_t)(any() & (uint32_t)most);
    case 1:
        return (int32_t)(any() % (uint32_t)(2 * large)) - large;
    case 2:
        return most;
    case 3:
        return 0;
    case 4:
        return -more;
    case 5:
        return more;
    case 6:
        return i ? most : most - 18; /* 2^255 - 19 */
    case 7:
        return i == 0;
    default:
        return any() & 1 ? most : 0;
    }
}

static int fields(void)
{
    int wrong = 0;

    for (int n = 0; n < 1500; ++n)
    {
        Field field;
        Field otherField;
        Field nextField;
        Field thirdField;

        for (int i = 0; i < 10; ++i)
        {
            field[i] = piece(n / 9 % 9, i);
            otherField[i] = piece(n % 9, i);
        }

        plain(nextField, field, otherField);
        updraft_fe_mul(thirdField, field, otherField);

        for (int i = 0; i < 10; ++i)
        {
            wrong += thirdField[i] < 0 || thirdField[i] > (1 << bits(i)) - 1 + (i ? 0 : 19);
        }

        only(nextField);
        only(thirdField);
        wrong += memcmp(nextField, thirdField, sizeof nextField) != 0;
        plain(nextField, field, field);
        updraft_fe_sq(thirdField, field);
        only(nextField);
        only(thirdField);
        wrong += memcmp(nextField, thirdField, sizeof nextField) != 0;
    }

    return wrong;
}

static uint64_t slowly(uint64_t a, uint64_t b)
{
    uint64_t r = 0;

    for (; b; b >>= 1, a <<= 1)
    {
        if (b & 1)
        {
            r += a;
        }
    }

    return r;
}

static int longs(void)
{
    static const uint64_t edges[] =
    {
        0, 1, 2, 0xffff, 0x10000, 0x7fffffff, 0x80000000u, 0xffffffffu, 0x100000000ull, 0x7fffffffffffffffull,
        0x8000000000000000ull, 0xffffffff00000000ull, 0xffffffff80000000ull, 0xffffffffffffffffull,
        0xfffffffffffffffeull
    };

    enum
    {
        kEdges = sizeof edges / sizeof *edges
    };

    int wrong = 0;

    for (int i = 0; i < 20000; ++i)
    {
        volatile uint64_t a = i < kEdges * kEdges ? edges[i / kEdges] : (uint64_t)any() << 32 | any(),
                          b = i < kEdges * kEdges ? edges[i % kEdges]
                              : i & 1             ? any()
                                                  : (uint64_t)any() << 32 | any();

        wrong += a * b != slowly(a, b);
    }

    return wrong;
}

static void bytes(unsigned char* to, const char* hex)
{
    for (; *hex; hex += 2)
    {
        int v = 0;

        for (int i = 0; i < 2; ++i)
        {
            v = v * 16 + (hex[i] > '9' ? hex[i] - 'a' + 10 : hex[i] - '0');
        }

        *to++ = (unsigned char)v;
    }
}

static int examples(void)
{
    unsigned char seed[32];
    unsigned char wants[64];
    unsigned char publicKey[32];
    unsigned char secret[64];
    unsigned char signature[64];
    unsigned char point[32];
    unsigned char shared[32];
    int wrong = 0;

    bytes(seed, "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60");
    crypto_sign_seed_keypair(publicKey, secret, seed);
    bytes(wants, "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
    wrong += memcmp(wants, publicKey, 32) != 0;
    crypto_sign_detached(signature, 0, (const unsigned char*)"", 0, secret);
    bytes(
        wants,
        "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b");
    wrong += memcmp(wants, signature, 64) != 0;
    wrong += crypto_sign_verify_detached(signature, (const unsigned char*)"", 0, publicKey) != 0;
    signature[40] ^= 1;
    wrong += crypto_sign_verify_detached(signature, (const unsigned char*)"", 0, publicKey) == 0;
    bytes(seed, "a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4");
    bytes(point, "e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c");
    bytes(wants, "c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552");
    wrong += crypto_scalarmult(shared, seed, point) != 0 || memcmp(wants, shared, 32) != 0;
    return wrong;
}

void entry(void)
{
    if (longs())
    {
        leave("wrong: 64 bits\n");
    }

    if (fields())
    {
        leave("wrong: the field\n");
    }

    if (examples())
    {
        leave("wrong: the examples of the RFCs\n");
    }

    leave("right\n");
}
