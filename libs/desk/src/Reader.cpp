#include "Reader.h"

#include <cmath>

namespace updraft::desk
{

int Reader::small()
{
    std::uint32_t n = 0;
    for (int shift = 0; shift < 21; shift += 7)
    {
        const auto number = num<std::uint8_t>();

        n |= std::uint32_t(number & 0x7F) << shift;
        check(number != 0 || shift == 0); // one way to write each number

        if (!(number & 0x80))
        {
            return int(n >> 1) ^ -int(n & 1);
        }
    }

    check(false); // longer than any step
    return 0;
}

} // namespace updraft::desk
