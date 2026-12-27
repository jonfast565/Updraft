#include "updraft/model/AssignedSoftware.h"

#include "updraft/model/Catalog.h"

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
    Json o = Json::Object{};

    for (const auto& [package, i] : items)
    {
        o.set(package, Json().set("number", i.number).set("required", i.required));
    }

    return o;
}

AssignedRecord AssignedRecord::parse(std::string_view text)
{
    AssignedRecord r;

    const Json o = Json::parse(text).value_or(Json());
    for (const auto& [package, e] : o.object())
    {
        if (const auto number = e["number"].integer(); number && Grant::validId(package))
        {
            r.m_entries[package] =
            {
                *number, int(e["tries"].asInt()), e["done"].asBool(),
                base::Time::parseIso(e["last"].asString()).value_or(base::TimePoint{})
            };
        }
    }

    return r;
}

std::string AssignedRecord::dump() const
{
    if (m_entries.empty())
    {
        return {};
    }

    Json o = Json::Object{};

    for (const auto& [package, e] : m_entries)
    {
        o.set(package, Json()
                           .set("number", e.number)
                           .set("tries", e.tries)
                           .set("done", e.done)
                           .set("last", base::Time::toIso(e.last)));
    }

    return o.dump();
}

void AssignedRecord::keepOnly(const AssignedSoftware::Items& items)
{
    std::erase_if(m_entries,
                  [&](const auto& e)
                  {
                      return !items.contains(e.first);
                  });
}

AssignedRecord::Entry AssignedRecord::of(const std::string& package, const Item& item) const
{
    const auto it = m_entries.find(package);
    return it != m_entries.end() && it->second.number == item.number ? it->second : Entry{ item.number };
}

bool AssignedRecord::due(const std::string& package, const Item& item, base::TimePoint now) const
{
    const Entry e = of(package, item);
    const bool rests = e.tries > 0 && now >= e.last && now - e.last < kApart;
    return !rests && why(package, item).empty();
}

void AssignedRecord::trying(const std::string& package, const Item& item, base::TimePoint now)
{
    Entry e = of(package, item);
    ++e.tries;
    e.last = now;
    m_entries[package] = e;
}

void AssignedRecord::here(const std::string& package, const Item& item)
{
    m_entries[package] = { item.number, 0, true };
}

std::string AssignedRecord::why(const std::string& package, const Item& item) const
{
    const Entry e = of(package, item);

    if (e.done && !item.required)
    {
        return "removed";
    }

    return e.tries >= kTries ? "failed" : "";
}

} // namespace updraft
