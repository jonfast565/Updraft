#include "Writer.h"

#include <cmath>

namespace updraft::desk
{

Writer& Writer::small(int v)
{
    auto n = (std::uint32_t(v) << 1) ^ std::uint32_t(v >> 31);

    for (; n >= 0x80; n >>= 7)
    {
        u8(std::uint8_t(n | 0x80));
    }

    u8(std::uint8_t(n));
    return *this;
}

} // namespace updraft::desk
