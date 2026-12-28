#include "updraft/model/AssignedRecord.h"

#include "updraft/model/AssignedSoftware.h"
#include "updraft/model/Grant.h"

namespace updraft
{

using base::Json;

AssignedRecord AssignedRecord::parse(std::string_view text)
{
    AssignedRecord record;

    const Json parsed = Json::parse(text).value_or(Json());
    for (const auto& [package, e] : parsed.object())
    {
        if (const auto number = e["number"].integer(); number && Grant::validId(package))
        {
            record.m_entries[package] =
            {
                *number, int(e["tries"].asInt()), e["done"].asBool(),
                base::Time::parseIso(e["last"].asString()).value_or(base::TimePoint{})
            };
        }
    }

    return record;
}

std::string AssignedRecord::dump() const
{
    if (m_entries.empty())
    {
        return {};
    }

    Json object = Json::Object{};

    for (const auto& [package, e] : m_entries)
    {
        object.set(package, Json()
                                .set("number", e.number)
                                .set("tries", e.tries)
                                .set("done", e.done)
                                .set("last", base::Time::toIso(e.last)));
    }

    return object.dump();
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
    const Entry entry = of(package, item);
    const bool rests = entry.tries > 0 && now >= entry.last && now - entry.last < kApart;

    return !rests && why(package, item).empty();
}

void AssignedRecord::trying(const std::string& package, const Item& item, base::TimePoint now)
{
    Entry entry = of(package, item);

    ++entry.tries;
    entry.last = now;
    m_entries[package] = entry;
}

void AssignedRecord::here(const std::string& package, const Item& item)
{
    m_entries[package] = { item.number, 0, true };
}

std::string AssignedRecord::why(const std::string& package, const Item& item) const
{
    const Entry entry = of(package, item);

    if (entry.done && !item.required)
    {
        return "removed";
    }

    return entry.tries >= kTries ? "failed" : "";
}

} // namespace updraft
