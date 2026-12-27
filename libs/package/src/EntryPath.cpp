#include "updraft/package/Package.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::pkg
{

std::string Package::validateEntryPath(std::string_view p)
{
    if (p.empty())
    {
        return "empty path";
    }

    if (base::Text::utf16Length(p) > 1024)
    {
        return "path is too long";
    }

    if (p.front() == '/')
    {
        return "absolute path";
    }

    if (p.find('\\') != std::string_view::npos)
    {
        return "backslash in path";
    }

    if (p.size() >= 2 && p[1] == ':')
    {
        return "drive-letter path";
    }

    for (const char c : p)
    {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f)
        {
            return "control character in path";
        }
    }

    for (std::size_t start = 0;;)
    {
        const std::size_t end = std::min(p.find('/', start), p.size());
        const std::string_view part = p.substr(start, end - start);

        if (part.empty())
        {
            return "empty path component";
        }

        if (part == "." || part == "..")
        {
            return "'" + std::string(part) + "' path component";
        }

        if (part.find(':') != std::string_view::npos)
        {
            return "':' in path component";
        }

        if (end == p.size())
        {
            return {};
        }

        start = end + 1;
    }
}

} // namespace updraft::pkg
