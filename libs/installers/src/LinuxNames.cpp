#include "updraft/installers/LinuxNames.h"

#include "updraft/base/Text.h"

#include <cctype>

namespace updraft::installers
{

using base::Text;

std::string LinuxNames::version(const std::string& semver)
{
    const std::size_t dash = semver.find('-');

    if (dash == std::string::npos)
    {
        return semver;
    }

    return semver.substr(0, dash) + '~' + Text::replaceAll(semver.substr(dash + 1), "-", ".");
}

const char* LinuxNames::dashesFor(unsigned char byte)
{
    // one '-' per UTF-16 unit of a non-ASCII character, as before
    if (byte < 0xC0)
    {
        return "";
    }

    return byte >= 0xF0 ? "--" : "-";
}

std::string LinuxNames::package(const std::string& product)
{
    std::string text;

    for (const char each : product)
    {
        const auto character = static_cast<unsigned char>(each);

        if (character >= 0x80)
        {
            text += dashesFor(character);
            continue;
        }

        const char lower = char(std::tolower(character));
        const bool isAllowed = (lower >= 'a' && lower <= 'z') || (lower >= '0' && lower <= '9') || lower == '+' ||
                               lower == '.' || lower == '-';

        text += isAllowed ? lower : '-';
    }

    if (text.size() < 2)
    {
        text += "-app";
    }

    if (!std::isalnum(static_cast<unsigned char>(text.front())))
    {
        text.insert(text.begin(), 'p');
    }

    return text;
}

} // namespace updraft::installers
