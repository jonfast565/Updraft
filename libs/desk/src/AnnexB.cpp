#include "updraft/desk/AnnexB.h"

#include <cstddef>

namespace updraft::desk
{

std::vector<std::string_view> AnnexB::units(std::string_view s)
{
    std::vector<std::string_view> out;

    static constexpr std::string_view kStart("\0\0\1", 3);
    std::size_t at = s.find(kStart);
    while (at != std::string_view::npos)
    {
        const std::size_t from = at + 3;

        at = s.find(kStart, from);

        std::string_view unit = s.substr(from, at == std::string_view::npos ? std::string_view::npos : at - from);

        while (!unit.empty() && unit.back() == '\0')
        {
            unit.remove_suffix(1); // a four-byte start code, or padding
        }

        if (!unit.empty())
        {
            out.push_back(unit);
        }
    }

    return out;
}

void AnnexB::append(std::string* stream, std::string_view unit)
{
    stream->append("\0\0\0\1", 4).append(unit);
}

} // namespace updraft::desk
