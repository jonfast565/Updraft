#include "Leftovers.h"

#include "Ground.h"
#include "Installed.h"

#include <set>

namespace updraft::legacy
{

Leftovers::Leftovers(const Ground& ground, const std::set<Installed>& before, std::set<Installed>* now)
{
    std::set<std::string> kept;

    for (const Installed& i : *now)
    {
        kept.insert(i.target);
    }

    for (const Installed& i : before)
    {
        if (kept.count(i.target) && i.kind != "reg")
        {
            continue;
        }

        if (i.kind == "link" || (i.kind == "file" && !i.meta.empty() && ground.sha256(i.target) == i.meta))
        {
            files.push_back(i.target);
        }
        else if (i.kind == "dir")
        {
            folders.push_back(i.target);
        }
        else
        {
            now->insert(i);
        }
    }
}

} // namespace updraft::legacy
