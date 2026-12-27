#include "Ace.h"

#include <cstdint>
#include <string>

namespace updraft::legacy
{

std::string Ace::little(std::uint32_t n, int bytes)
{
    std::string out;

    for (int i = 0; i < bytes; ++i)
    {
        out += char(n >> (8 * i) & 0xff);
    }

    return out;
}

} // namespace updraft::legacy
