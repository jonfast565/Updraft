#include "Parts.h"

#include "updraft/fleet/PackageVersion.h"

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

    std::string_view d = s->substr(0, n);
    s->remove_prefix(n);
    d.remove_prefix(std::min(d.find_first_not_of('0'), d.size()));
    return d;
}

std::optional<Parts> Parts::of(std::string_view s, std::string_view versionChars, std::string_view releaseChars)
{
    if (s.empty() || s.size() > PackageVersion::kMaxLength)
    {
        return std::nullopt;
    }

    Parts p;

    if (const std::size_t colon = s.find(':'); colon != std::string_view::npos)
    {
        const std::string_view e = s.substr(0, colon);

        if (e.empty() || e.size() > 9 || !std::all_of(e.begin(), e.end(), digit))
        {
            return std::nullopt;
        }

        std::string_view rest = e;
        p.epoch = number(&rest);
        s.remove_prefix(colon + 1);
    }

    if (const std::size_t dash = s.rfind('-'); dash != std::string_view::npos)
    {
        p.release = s.substr(dash + 1);
        p.hasRelease = true;
        s = s.substr(0, dash);
    }

    p.version = s;

    if (!wordOf(p.version, versionChars) || (p.hasRelease && !wordOf(p.release, releaseChars)))
    {
        return std::nullopt;
    }

    return p;
}

} // namespace updraft::fleet
