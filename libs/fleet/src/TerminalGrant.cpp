#include "updraft/fleet/TerminalGrant.h"

namespace updraft::fleet
{

using base::Json;

bool TerminalGrant::read(const Json& o, TerminalGrant* out, std::string* why)
{
    TerminalGrant g;

    if (!readCommon(o, "terminal", {}, &g, why))
    {
        return false;
    }

    *out = std::move(g);
    return true;
}

} // namespace updraft::fleet
