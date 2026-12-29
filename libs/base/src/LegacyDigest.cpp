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
std::string LegacyDigest::padded(std::string_view data, bool bigEndianLength, std::uint64_t before)
{
    std::string text(data);
    const std::uint64_t bits = (before + data.size()) * 8;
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
    Md5 sum;

    sum.add(data);
    return sum.finish();
}

void LegacyDigest::Md5::add(std::string_view data)
{
    m_rest.append(data);
    m_size += data.size();

    std::size_t block = 0;

    for (; block + 64 <= m_rest.size(); block += 64)
    {
        addMd5Block(m_rest, block, m_state);
    }

    m_rest.erase(0, block);
}

std::string LegacyDigest::Md5::finish()
{
    const std::string text = padded(m_rest, false, m_size - m_rest.size());
    for (std::size_t block = 0; block < text.size(); block += 64)
    {
        addMd5Block(text, block, m_state);
    }

    std::string out;

    for (const std::uint32_t part : m_state)
    {
        put(out, part, false);
    }

    return out;
}

void LegacyDigest::addMd5Block(const std::string& text, std::size_t block, std::uint32_t (&state)[4])
{
    static constexpr std::array<int, 64> kShift =
    {
        7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14,
        20, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6,
        10, 15, 21
    };

    // floor(abs(sin(i + 1)) * 2^32), tabulated by RFC 1321
    static constexpr std::array<std::uint32_t, 64> kSines =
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

    std::uint32_t words[16];

    for (int i = 0; i < 16; ++i)
    {
        words[i] = word(text, block + std::size_t(i) * 4, false);
    }

    // A, B, C and D of RFC 1321
    std::uint32_t wordA = state[0];
    std::uint32_t wordB = state[1];
    std::uint32_t wordC = state[2];
    std::uint32_t wordD = state[3];

    for (int i = 0; i < 64; ++i)
    {
        const std::uint32_t sum =
            wordA + md5Mix(i, wordB, wordC, wordD) + kSines[std::size_t(i)] + words[md5WordIndex(i)];

        wordA = wordD;
        wordD = wordC;
        wordC = wordB;
        wordB += rotl(sum, kShift[std::size_t(i)]);
    }

    state[0] += wordA;
    state[1] += wordB;
    state[2] += wordC;
    state[3] += wordD;
}

std::uint32_t LegacyDigest::md5Mix(int step, std::uint32_t wordB, std::uint32_t wordC, std::uint32_t wordD)
{
    if (step < 16)
    {
        return (wordB & wordC) | (~wordB & wordD);
    }

    if (step < 32)
    {
        return (wordD & wordB) | (~wordD & wordC);
    }

    if (step < 48)
    {
        return wordB ^ wordC ^ wordD;
    }

    return wordC ^ (wordB | ~wordD);
}

int LegacyDigest::md5WordIndex(int step)
{
    if (step < 16)
    {
        return step;
    }

    if (step < 32)
    {
        return (5 * step + 1) % 16;
    }

    if (step < 48)
    {
        return (3 * step + 5) % 16;
    }

    return (7 * step) % 16;
}

std::string LegacyDigest::sha1(std::string_view data)
{
    std::uint32_t state[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };

    const std::string text = padded(data, true);
    for (std::size_t block = 0; block < text.size(); block += 64)
    {
        addSha1Block(text, block, state);
    }

    std::string out;

    for (const std::uint32_t part : state)
    {
        put(out, part, true);
    }

    return out;
}

void LegacyDigest::addSha1Block(const std::string& text, std::size_t block, std::uint32_t (&state)[5])
{
    std::uint32_t words[80];

    for (int i = 0; i < 16; ++i)
    {
        words[i] = word(text, block + std::size_t(i) * 4, true);
    }

    for (int i = 16; i < 80; ++i)
    {
        words[i] = rotl(words[i - 3] ^ words[i - 8] ^ words[i - 14] ^ words[i - 16], 1);
    }

    // A to E of FIPS 180
    std::uint32_t wordA = state[0];
    std::uint32_t wordB = state[1];
    std::uint32_t wordC = state[2];
    std::uint32_t wordD = state[3];
    std::uint32_t wordE = state[4];

    for (int i = 0; i < 80; ++i)
    {
        const std::uint32_t sum = rotl(wordA, 5) + sha1Mix(i, wordB, wordC, wordD) + wordE + words[i];

        wordE = wordD;
        wordD = wordC;
        wordC = rotl(wordB, 30);
        wordB = wordA;
        wordA = sum;
    }

    state[0] += wordA;
    state[1] += wordB;
    state[2] += wordC;
    state[3] += wordD;
    state[4] += wordE;
}

// The function of the step and its constant, added up.
std::uint32_t LegacyDigest::sha1Mix(int step, std::uint32_t wordB, std::uint32_t wordC, std::uint32_t wordD)
{
    if (step < 20)
    {
        return ((wordB & wordC) | (~wordB & wordD)) + 0x5A827999;
    }

    if (step < 40)
    {
        return (wordB ^ wordC ^ wordD) + 0x6ED9EBA1;
    }

    if (step < 60)
    {
        return ((wordB & wordC) | (wordB & wordD) | (wordC & wordD)) + 0x8F1BBCDC;
    }

    return (wordB ^ wordC ^ wordD) + 0xCA62C1D6;
}

} // namespace updraft::base
