#include "updraft/fleet/SerialsJson.h"

namespace updraft::fleet
{

base::Json SerialsJson::of(const Serials& serials)
{
    base::Json json
    {
        base::Json::Object{}
    };

    for (const auto& [account, serial] : serials)
    {
        json.set(account, serial);
    }

    return json;
}

std::optional<Serials> SerialsJson::read(const base::Json& o)
{
    if (!o.isObject())
    {
        return std::nullopt;
    }

    Serials out;

    for (const auto& [account, serial] : o.object())
    {
        if (!serial.integer() || *serial.integer() < 1)
        {
            return std::nullopt;
        }

        out[account] = *serial.integer();
    }

    return out;
}

} // namespace updraft::fleet
