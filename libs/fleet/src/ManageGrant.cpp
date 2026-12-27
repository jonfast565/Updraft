#include "updraft/fleet/ManageGrant.h"

namespace updraft::fleet
{

using base::Json;

bool ManageGrant::read(const Json& o, ManageGrant* out, std::string* why)
{
    ManageGrant g;

    if (!readCommon(o, "manage", "scope", &g, why) || !readScope(o, "manage", &g.control, why))
    {
        return false;
    }

    *out = std::move(g);
    return true;
}

} // namespace updraft::fleet
