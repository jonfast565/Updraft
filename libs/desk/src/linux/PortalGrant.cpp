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

    PortalGrant grant;
    const Json& streams = results["streams"];

    if (!streams.isArray() || streams.size() == 0 || streams.size() > 16)
    {
        return fail("the portal shared no screen");
    }

    for (const Json& s : streams.array())
    {
        const auto node = s[std::size_t(0)].integer();
        const Json& json = s[std::size_t(1)];

        if (!node || *node < 0 || *node > 0xFFFFFFFFLL || !json.isObject())
        {
            return fail("the portal's answer is not understood");
        }

        PortalStream out;
        out.node = std::uint32_t(*node);

        const auto pair = [&json](const char* key, double* a, double* b)
        {
            if (!json.contains(key))
            {
                return true;
            }

            const Json& one = json[key];
            *a = one[std::size_t(0)].asNumber();
            *b = one[std::size_t(1)].asNumber();

            return one.isArray() && one.size() == 2 && one[std::size_t(0)].isNumber() && one[std::size_t(1)].isNumber();
        };

        if (!pair("position", &out.x, &out.y) || !pair("size", &out.width, &out.height) || out.width < 0 ||
            out.height < 0)
        {
            return fail("the portal's answer is not understood");
        }

        out.mapping = json["mapping_id"].asString();
        grant.streams.push_back(std::move(out));
    }

    grant.devices = std::uint32_t(std::clamp<std::int64_t>(results["devices"].asInt(0), 0, 0xFFFFFFFFLL));
    grant.restoreToken = results["restore_token"].asString();

    if (grant.restoreToken.size() > 4096)
    {
        grant.restoreToken.clear();
    }

    return grant;
}

} // namespace updraft::desk
