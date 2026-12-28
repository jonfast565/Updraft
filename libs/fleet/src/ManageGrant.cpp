#include "updraft/fleet/ManageGrant.h"

namespace updraft::fleet
{

using base::Json;

bool ManageGrant::read(const Json& o, ManageGrant* out, std::string* why)
{
    ManageGrant grant;

    if (!readCommon(o, "manage", "scope", &grant, why) || !readScope(o, "manage", &grant.control, why))
    {
        return false;
    }

    *out = std::move(grant);

    return true;
}

} // namespace updraft::fleet
