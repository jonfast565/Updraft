#include "BitDigits.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::base
{

std::string BitDigits::encodeBits(std::string_view raw, int bits, std::string_view alphabet)
{
    std::string out;
    std::uint32_t acc = 0;
    int have = 0;

    for (const unsigned char c : raw)
    {
        acc = (acc << 8) | c;

        for (have += 8; have >= bits; have -= bits)
        {
            out += alphabet[(acc >> (have - bits)) & ((1u << bits) - 1)];
        }

        acc &= (1u << have) - 1;
    }

    if (have > 0)
    {
        out += alphabet[(acc << (bits - have)) & ((1u << bits) - 1)];
    }

    return out;
}

} // namespace updraft::base
