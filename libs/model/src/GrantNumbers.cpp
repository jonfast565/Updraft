#include "updraft/model/GrantNumbers.h"

#include "updraft/base/Json.h"
#include "updraft/model/Grant.h"

namespace updraft
{

using base::Json;

bool GrantNumbers::restore(std::string_view saved)
{
    if (saved.empty())
    {
        m_seen.clear();
        return true;
    }

    const auto o = Json::parse(saved);

    if (!o || !o->isObject())
    {
        return false;
    }

    std::map<std::string, std::int64_t> seen;

    for (const auto& [package, number] : o->object())
    {
        if (!Grant::validId(package) || !number.integer() || *number.integer() < 1)
        {
            return false;
        }

        seen[package] = *number.integer();
    }

    m_seen = std::move(seen);
    return true;
}

std::string GrantNumbers::toJson() const
{
    Json o = Json::Object{};

    for (const auto& [package, number] : m_seen)
    {
        o.set(package, number);
    }

    return m_seen.empty() ? std::string() : o.dump();
}

bool GrantNumbers::take(const Grant& g, bool* news)
{
    std::int64_t& seen = m_seen[g.package];

    if (g.number < seen)
    {
        return false;
    }

    if (g.number > seen && news)
    {
        *news = true;
    }

    seen = g.number;
    return true;
}

} // namespace updraft
