#include "updraft/legacy/RegValue.h"

#include <algorithm>

namespace updraft::legacy
{

RegValue RegValue::number(std::uint64_t n, bool wide)
{
    RegValue value
    {
        wide ? kQword : kDword,
        {}
    };

    for (int i = 0; i < (wide ? 8 : 4); ++i)
    {
        value.bytes += char(n >> (8 * i) & 0xff);
    }

    return value;
}

RegValue RegValue::text(std::string s, bool expand)
{
    s += '\0';
    return { expand ? kExpand : kText, std::move(s) };
}

std::string RegValue::shown() const
{
    if (type == kText || type == kExpand)
    {
        return bytes.substr(0, bytes.find('\0'));
    }

    if (type != kDword && type != kQword)
    {
        return {};
    }

    std::uint64_t n = 0;

    for (std::size_t i = std::min<std::size_t>(bytes.size(), 8); i > 0; --i)
    {
        n = n << 8 | static_cast<unsigned char>(bytes[i - 1]);
    }

    return std::to_string(n);
}

} // namespace updraft::legacy
