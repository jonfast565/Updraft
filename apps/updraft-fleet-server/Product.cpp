#include "Product.h"

#include "FleetFields.h"
#include "updraft/base/Json.h"
#include "updraft/base/Version.h"

std::optional<Product> Product::of(const updraft::base::Json& p)
{
    Product r
    {
        p["product"].asString(),
        p["installed"].asString(),
        FleetFields::left(p["channel"].asString(), 40),
        p["install_mode"].asString(),
        p["ready"].asString(),
        p["ready_reason"].asString(),
        p["install_at"].asString(),
        p["delivery"].asString()
    };

    if (r.product.empty() || !FleetFields::plainText(r.product, 100))
    {
        return std::nullopt;
    }

    if (!r.installed.empty() && !updraft::base::Version::parse(r.installed))
    {
        return std::nullopt;
    }

    if (!r.mode.empty() && !oneOf(r.mode, kModes))
    {
        return std::nullopt;
    }

    if (!r.delivery.empty() && r.delivery != "vendor")
    {
        return std::nullopt;
    }

    if (r.ready.empty())
    {
        r.reason.clear();
        r.at.clear();
        return r;
    }

    if (!updraft::base::Version::parse(r.ready) || !oneOf(r.reason, kReasons))
    {
        return std::nullopt;
    }

    if (!r.at.empty() && !FleetFields::isoTime(r.at))
    {
        return std::nullopt;
    }

    return r;
}
