#include "updraft/legacy/Trail.h"

namespace updraft::legacy
{

bool Trail::misled(const std::string& path, const Look& look, End end)
{
    return misled(path, look, end, 0);
}

bool Trail::misled(const std::string& path, const Look& look, End end, int depth)
{
    constexpr int kMostLinks = 32;
    if (depth > kMostLinks || path.empty() || path[0] != '/')
    {
        return true;
    }

    for (std::size_t cut = path.find('/', 1);; cut = path.find('/', cut + 1))
    {
        const bool last = cut == std::string::npos;
        const std::string part = path.substr(0, cut);

        if (last && end == End::Itself)
        {
            return false;
        }

        const auto seen = look(part);

        if (!seen)
        {
            return false; // nothing there, so nothing below it either
        }

        if (!seen->link.empty())
        {
            const std::size_t slash = part.rfind('/');

            const auto in = look(slash == 0 ? "/" : part.substr(0, slash));
            if (!seen->root || !in || !in->root || (in->others && !in->sticky))
            {
                return true;
            }

            // root's own link, such as /tmp: the way goes on where it leads
            const std::string to = seen->link[0] == '/' ? seen->link : part.substr(0, slash + 1) + seen->link;
            return misled(last ? to : to + path.substr(cut), look, last ? End::Followed : end, depth + 1);
        }

        if (last)
        {
            return false;
        }
    }
}

} // namespace updraft::legacy
