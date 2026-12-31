#include "Parts.h"

#include "updraft/rule_lang/PackageVersion.h"

#include <algorithm>

namespace updraft::fleet
{

std::string_view Parts::number(std::string_view* s)
{
    std::size_t n = 0;

    while (n < s->size() && digit((*s)[n]))
    {
        ++n;
    }

    std::string_view part = s->substr(0, n);

    s->remove_prefix(n);
    part.remove_prefix(std::min(part.find_first_not_of('0'), part.size()));
    return part;
}

std::optional<Parts> Parts::of(std::string_view s, std::string_view versionChars, std::string_view releaseChars)
{
    if (s.empty() || s.size() > PackageVersion::kMaxLength)
    {
        return std::nullopt;
    }

    Parts parts;

    if (const std::size_t colon = s.find(':'); colon != std::string_view::npos)
    {
        const std::string_view part = s.substr(0, colon);

        if (part.empty() || part.size() > 9 || !std::all_of(part.begin(), part.end(), digit))
        {
            return std::nullopt;
        }

        std::string_view rest = part;

        parts.epoch = number(&rest);
        s.remove_prefix(colon + 1);
    }

    if (const std::size_t dash = s.rfind('-'); dash != std::string_view::npos)
    {
        parts.release = s.substr(dash + 1);
        parts.hasRelease = true;
        s = s.substr(0, dash);
    }

    parts.version = s;

    if (!wordOf(parts.version, versionChars) || (parts.hasRelease && !wordOf(parts.release, releaseChars)))
    {
        return std::nullopt;
    }

    return parts;
}

} // namespace updraft::fleet
