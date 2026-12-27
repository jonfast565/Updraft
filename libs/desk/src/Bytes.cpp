#include "Bytes.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace updraft::desk
{

bool Bytes::take32(std::string_view* s, std::uint32_t* v)
{
    if (s->size() < 4)
    {
        return false;
    }

    *v = 0;
    for (int i = 0; i < 4; ++i)
    {
        *v |= std::uint32_t(static_cast<unsigned char>((*s)[std::size_t(i)])) << (8 * i);
    }

    s->remove_prefix(4);
    return true;
}

} // namespace updraft::desk
