#include "PortalGrant.h"

#include "PortalStream.h"

#include <algorithm>

namespace updraft::desk
{

using base::Json;

std::optional<PortalGrant> PortalGrant::read(const Json& results, std::string* why)
{
    const auto fail = [why](const char* text)
    {
        *why = text;
        return std::nullopt;
    };

    PortalGrant g;
    const Json& streams = results["streams"];

    if (!streams.isArray() || streams.size() == 0 || streams.size() > 16)
    {
        return fail("the portal shared no screen");
    }

    for (const Json& s : streams.array())
    {
        const auto node = s[std::size_t(0)].integer();
        const Json& p = s[std::size_t(1)];

        if (!node || *node < 0 || *node > 0xFFFFFFFFLL || !p.isObject())
        {
            return fail("the portal's answer is not understood");
        }

        PortalStream out;
        out.node = std::uint32_t(*node);
        const auto pair = [&p](const char* key, double* a, double* b)
        {
            if (!p.contains(key))
            {
                return true;
            }

            const Json& v = p[key];
            *a = v[std::size_t(0)].asNumber();
            *b = v[std::size_t(1)].asNumber();
            return v.isArray() && v.size() == 2 && v[std::size_t(0)].isNumber() && v[std::size_t(1)].isNumber();
        };

        if (!pair("position", &out.x, &out.y) || !pair("size", &out.width, &out.height) || out.width < 0 ||
            out.height < 0)
        {
            return fail("the portal's answer is not understood");
        }

        out.mapping = p["mapping_id"].asString();
        g.streams.push_back(std::move(out));
    }

    g.devices = std::uint32_t(std::clamp<std::int64_t>(results["devices"].asInt(0), 0, 0xFFFFFFFFLL));
    g.restoreToken = results["restore_token"].asString();

    if (g.restoreToken.size() > 4096)
    {
        g.restoreToken.clear();
    }

    return g;
}

} // namespace updraft::desk
