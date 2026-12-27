#include "updraft/model/ResolveContext.h"

#include "updraft/base/Json.h"

namespace updraft
{

using base::Json;

std::vector<std::string> ResolveContext::groupsIn(std::string_view ownFile)
{
    std::vector<std::string> out;

    const auto own = base::Json::parse(ownFile);
    if (own)
    {
        for (const base::Json& g : (*own)["host_groups"].array())
        {
            out.push_back(g.asString());
        }
    }

    return out;
}

} // namespace updraft
