#include "updraft/fleet/FilesGrant.h"

namespace updraft::fleet
{

using base::Json;

bool FilesGrant::read(const Json& o, FilesGrant* out, std::string* why)
{
    FilesGrant grant;

    if (!readCommon(o, "files", "scope", &grant, why) || !readScope(o, "files", &grant.change, why))
    {
        return false;
    }

    *out = std::move(grant);

    return true;
}

} // namespace updraft::fleet
