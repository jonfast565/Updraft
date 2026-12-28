#include "CommandField.h"

#include "updraft/base/Text.h"

#include <cctype>
#include <cstddef>

namespace updraft::fleet
{

bool CommandField::line(std::string_view s, std::size_t max)
{
    const std::size_t n = base::Text::utf16Length(s);

    const auto data = [](char c)
    {
        return static_cast<unsigned char>(c) >= 0x20;
    };

    return n >= 1 && n <= max && all(s, data);
}

} // namespace updraft::fleet
