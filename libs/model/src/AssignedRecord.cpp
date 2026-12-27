#include "updraft/model/AssignedRecord.h"

#include "updraft/model/AssignedSoftware.h"
#include "updraft/model/Grant.h"

namespace updraft
{

using base::Json;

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
    const auto matches = [&](const auto& e)
    {
        return !items.contains(e.first);
    };

    std::erase_if(m_entries, matches);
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
