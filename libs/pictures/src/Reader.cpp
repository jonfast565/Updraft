#include "Reader.h"

#include <cstddef>
#include <cstdint>

namespace updraft::pictures
{

std::uint32_t Reader::number(std::uint64_t at, unsigned size, bool big)
{
    if (at > data.size() || data.size() - at < size)
    {
        ok = false;
        return 0;
    }

    std::uint32_t n = 0;

    for (unsigned i = 0; i < size; ++i)
    {
        n = n << 8 | static_cast<unsigned char>(data[std::size_t(at) + (big ? i : size - 1 - i)]);
    }

    return n;
}

} // namespace updraft::pictures
