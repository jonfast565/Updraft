#include "updraft/base/LegacyDigest.h"

#include <array>
#include <cstdint>

namespace updraft::base
{

std::uint32_t LegacyDigest::rotl(std::uint32_t x, int n)
{
    return (x << n) | (x >> (32 - n));
}

// The message padded to whole 64-byte blocks, its bit length appended little- or big-endian.
std::string LegacyDigest::padded(std::string_view data, bool bigEndianLength)
{
    std::string text(data);
    const std::uint64_t bits = std::uint64_t(data.size()) * 8;
    text += char(0x80);

    while (text.size() % 64 != 56)
    {
        text += '\0';
    }

    for (int i = 0; i < 8; ++i)
    {
        text += char(bits >> (8 * (bigEndianLength ? 7 - i : i)));
    }

    return text;
}

std::uint32_t LegacyDigest::word(const std::string& m, std::size_t at, bool bigEndian)
{
    std::uint32_t w = 0;

    for (int i = 0; i < 4; ++i)
    {
        w |= std::uint32_t(static_cast<unsigned char>(m[at + std::size_t(i)])) << (8 * (bigEndian ? 3 - i : i));
    }

    return w;
}

void LegacyDigest::put(std::string& out, std::uint32_t v, bool bigEndian)
{
    for (int i = 0; i < 4; ++i)
    {
        out += char(v >> (8 * (bigEndian ? 3 - i : i)));
    }
}

std::string LegacyDigest::md5(std::string_view data)
{
    static constexpr std::array<int, 64> kShift =
    {
        7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14,
        20, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6,
        10, 15, 21
    };

    static const std::array<std::uint32_t, 64> kK = []
    {
        std::array<std::uint32_t, 64> k{};

        // floor(abs(sin(i + 1)) * 2^32), tabulated by RFC 1321
        static constexpr std::uint32_t t[64] =
        {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501, 0x698098d8,
            0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340,
            0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87,
            0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c,
            0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039,
            0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92,
            0xffeff47d, 0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb,
            0xeb86d391
        };

        for (int i = 0; i < 64; ++i)
        {
            k[std::size_t(i)] = t[i];
        }

        return k;
    }();
    std::uint32_t h[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };

    const std::string text = padded(data, false);
    for (std::size_t block = 0; block < text.size(); block += 64)
    {
        std::uint32_t w[16];

        for (int i = 0; i < 16; ++i)
        {
            w[i] = word(text, block + std::size_t(i) * 4, false);
        }

        std::uint32_t one = h[0];
        std::uint32_t otherOne = h[1];
        std::uint32_t c = h[2];
        std::uint32_t nextOne = h[3];

        for (int i = 0; i < 64; ++i)
        {
            std::uint32_t f;
            int g;

            if (i < 16)
            {
                f = (otherOne & c) | (~otherOne & nextOne);
                g = i;
            }
            else if (i < 32)
            {
                f = (nextOne & otherOne) | (~nextOne & c);
                g = (5 * i + 1) % 16;
            }
            else if (i < 48)
            {
                f = otherOne ^ c ^ nextOne;
                g = (3 * i + 5) % 16;
            }
            else
            {
                f = c ^ (otherOne | ~nextOne);
                g = (7 * i) % 16;
            }

            const std::uint32_t next = nextOne;
            nextOne = c;
            c = otherOne;
            otherOne = otherOne + rotl(one + f + kK[std::size_t(i)] + w[g], kShift[std::size_t(i)]);
            one = next;
        }

        h[0] += one;
        h[1] += otherOne;
        h[2] += c;
        h[3] += nextOne;
    }

    std::string out;

    for (const std::uint32_t v : h)
    {
        put(out, v, false);
    }

    return out;
}

std::string LegacyDigest::sha1(std::string_view data)
{
    std::uint32_t h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };

    const std::string text = padded(data, true);
    for (std::size_t block = 0; block < text.size(); block += 64)
    {
        std::uint32_t w[80];

        for (int i = 0; i < 16; ++i)
        {
            w[i] = word(text, block + std::size_t(i) * 4, true);
        }

        for (int i = 16; i < 80; ++i)
        {
            w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }

        std::uint32_t one = h[0];
        std::uint32_t otherOne = h[1];
        std::uint32_t c = h[2];
        std::uint32_t nextOne = h[3];
        std::uint32_t thirdOne = h[4];

        for (int i = 0; i < 80; ++i)
        {
            std::uint32_t f;
            std::uint32_t k;

            if (i < 20)
            {
                f = (otherOne & c) | (~otherOne & nextOne);
                k = 0x5A827999;
            }
            else if (i < 40)
            {
                f = otherOne ^ c ^ nextOne;
                k = 0x6ED9EBA1;
            }
            else if (i < 60)
            {
                f = (otherOne & c) | (otherOne & nextOne) | (c & nextOne);
                k = 0x8F1BBCDC;
            }
            else
            {
                f = otherOne ^ c ^ nextOne;
                k = 0xCA62C1D6;
            }

            const std::uint32_t t = rotl(one, 5) + f + thirdOne + k + w[i];
            thirdOne = nextOne;
            nextOne = c;
            c = rotl(otherOne, 30);
            otherOne = one;
            one = t;
        }

        h[0] += one;
        h[1] += otherOne;
        h[2] += c;
        h[3] += nextOne;
        h[4] += thirdOne;
    }

    std::string out;

    for (const std::uint32_t v : h)
    {
        put(out, v, true);
    }

    return out;
}

} // namespace updraft::base
