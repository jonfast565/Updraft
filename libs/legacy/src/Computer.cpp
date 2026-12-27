#include "updraft/legacy/Computer.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Text;

RegValue RegValue::number(std::uint64_t n, bool wide)
{
    RegValue v
    {
        wide ? kQword : kDword,
        {}
    };

    for (int i = 0; i < (wide ? 8 : 4); ++i)
    {
        v.bytes += char(n >> (8 * i) & 0xff);
    }

    return v;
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

std::string Registry::key(std::string_view hive, std::string_view path)
{
    const std::string h = Text::lower(hive);

    if (h != "hklm" && h != "hkcu" && h != "hkcr")
    {
        return {};
    }

    std::string sub = Text::replaceAll(path, "/", "\\");

    while (!sub.empty() && sub.front() == '\\')
    {
        sub.erase(0, 1);
    }

    while (!sub.empty() && sub.back() == '\\')
    {
        sub.pop_back();
    }

    if (sub.find('\n') != std::string::npos || sub.find('\0') != std::string::npos ||
        sub.find("\\\\") != std::string::npos)
    {
        return {};
    }

    const std::string name = h == "hklm" ? "HKLM" : h == "hkcu" ? "HKCU" : "HKCR";
    return sub.empty() ? name : name + "\\" + sub;
}

} // namespace updraft::legacy
