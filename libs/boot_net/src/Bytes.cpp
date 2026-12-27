#include "Bytes.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace updraft::boot_net
{

std::uint64_t Bytes::number(std::size_t at, int size, bool big)
{
    if (at > m_data.size() || m_data.size() - at < std::size_t(size))
    {
        ok = false;
        return 0;
    }

    std::uint64_t out = 0;

    for (int i = 0; i < size; ++i)
    {
        out = (out << 8) | static_cast<unsigned char>(m_data[at + std::size_t(big ? i : size - 1 - i)]);
    }

    return out;
}

std::string_view Bytes::piece(std::uint64_t at, std::uint64_t size)
{
    if (at > m_data.size() || size > m_data.size() - at)
    {
        ok = false;
        return {};
    }

    return m_data.substr(std::size_t(at), std::size_t(size));
}

} // namespace updraft::boot_net
