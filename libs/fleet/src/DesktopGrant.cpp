#include "updraft/fleet/DesktopGrant.h"

#include "updraft/base/Url.h"

namespace updraft::fleet
{

using base::Json;

bool DesktopGrant::read(const Json& o, DesktopGrant* out, std::string* why)
{
    DesktopGrant g;

    if (!readCommon(o, "desktop", "scope", &g, why))
    {
        return false;
    }

    bool control = false;

    if (!readScope(o, "desktop", &control, why))
    {
        return false;
    }

    g.scope = control ? Scope::Control : Scope::View;
    *out = std::move(g);
    return true;
}

Json DesktopGrant::toJson(const DesktopGrant& g)
{
    return commonJson(g).set("scope", scopeName(g.scope));
}

} // namespace updraft::fleet
