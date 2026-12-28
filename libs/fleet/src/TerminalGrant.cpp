#include "updraft/fleet/TerminalGrant.h"

namespace updraft::fleet
{

using base::Json;

bool TerminalGrant::read(const Json& o, TerminalGrant* out, std::string* why)
{
    TerminalGrant grant;

    if (!readCommon(o, "terminal", {}, &grant, why))
    {
        return false;
    }

    *out = std::move(grant);

    return true;
}

} // namespace updraft::fleet
