#include "updraft/model/AssignedSoftware.h"

#include "updraft/model/Grant.h"

namespace updraft
{

using base::Json;

std::optional<AssignedSoftware::Items> AssignedSoftware::parse(const Json& o, std::string* why)
{
    const auto refuse = [why](const std::string& reason)
    {
        if (why)
        {
            *why = reason;
        }

        return std::nullopt;
    };

    if (o.isNull())
    {
        return Items{};
    }

    if (!o.isObject() || o.size() > kMax)
    {
        return refuse("assigned must name at most " + std::to_string(kMax) + " packages");
    }

    Items items;

    for (const auto& [package, one] : o.object())
    {
        const auto number = one["number"].integer();

        const bool whole = one.isObject() && one.size() == 2 && number && *number > 0 && one["required"].isBool();
        if (!Grant::validId(package) || !whole)
        {
            return refuse("assigned: a package has a number, and whether it is required");
        }

        items[package] = { *number, one["required"].asBool() };
    }

    return items;
}

Json AssignedSoftware::toJson(const Items& items)
{
    Json object = Json::Object{};

    for (const auto& [package, i] : items)
    {
        object.set(package, Json().set("number", i.number).set("required", i.required));
    }

    return object;
}

} // namespace updraft
