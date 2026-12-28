#include "updraft/fleet/DesktopGrant.h"

#include "updraft/base/Url.h"

namespace updraft::fleet
{

using base::Json;

bool DesktopGrant::read(const Json& o, DesktopGrant* out, std::string* why)
{
    DesktopGrant grant;

    if (!readCommon(o, "desktop", "scope", &grant, why))
    {
        return false;
    }

    bool control = false;

    if (!readScope(o, "desktop", &control, why))
    {
        return false;
    }

    grant.scope = control ? Scope::Control : Scope::View;

    *out = std::move(grant);

    return true;
}

Json DesktopGrant::toJson(const DesktopGrant& g)
{
    return commonJson(g).set("scope", scopeName(g.scope));
}

} // namespace updraft::fleet
