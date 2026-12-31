#include "Product.h"

#include "FleetFields.h"
#include "updraft/base/Json.h"
#include "updraft/base/Version.h"

std::optional<Product> Product::of(const updraft::base::Json& p)
{
    Product product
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

    if (product.product.empty() || !FleetFields::plainText(product.product, 100))
    {
        return std::nullopt;
    }

    if (!product.installed.empty() && !updraft::base::Version::parse(product.installed))
    {
        return std::nullopt;
    }

    if (!product.mode.empty() && !oneOf(product.mode, kModes))
    {
        return std::nullopt;
    }

    if (!product.delivery.empty() && product.delivery != "vendor")
    {
        return std::nullopt;
    }

    if (product.ready.empty())
    {
        product.reason.clear();
        product.at.clear();
        return product;
    }

    if (!updraft::base::Version::parse(product.ready) || !oneOf(product.reason, kReasons))
    {
        return std::nullopt;
    }

    if (!product.at.empty() && !FleetFields::isoTime(product.at))
    {
        return std::nullopt;
    }

    return product;
}
