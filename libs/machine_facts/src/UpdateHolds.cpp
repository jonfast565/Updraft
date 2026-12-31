#include "updraft/machine_facts/UpdateHolds.h"

#include "updraft/base/Text.h"
#include "updraft/machine_facts/OsUpdates.h"

#include <algorithm>
#include <chrono>

namespace updraft::agent
{

using base::Json;
using base::Text;
using fleet::Packages;

namespace
{

std::string today(base::TimePoint now)
{
    return base::Time::toIso(now).substr(0, 10);
} // ISO days sort as text

}

std::string UpdateHolds::plusDays(const std::string& date, int days)
{
    const auto at = base::Time::parseIso(date + "T00:00:00Z");

    return at ? today(*at + std::chrono::hours(24 * days)) : std::string();
}

std::string UpdateHolds::refusal(const Packages& hold, int maxDays, base::TimePoint now)
{
    if (hold.until <= today(now))
    {
        return "hold-ended";
    }

    const int most = hold.packages.empty() ? std::min(maxDays, kPauseDays) : maxDays;

    return hold.until > plusDays(today(now), most) ? "hold-too-long" : "";
}

void UpdateHolds::hold(const Packages& p)
{
    for (const auto& r : p.packages)
    {
        m_kbs[r.name] = p.until;
    }

    if (!p.packages.empty())
    {
        return;
    }

    m_until = p.until;

    const std::string start = startFor(p.until);
    if (std::ranges::find(m_written, start) == m_written.end())
    {
        m_written.push_back(start);
    }
}

void UpdateHolds::release(const std::vector<fleet::PackageRef>& kbs)
{
    for (const auto& r : kbs)
    {
        if (const auto it = m_kbs.find(r.name); it != m_kbs.end())
        {
            it->second.clear();
        }
    }

    if (!kbs.empty())
    {
        return;
    }

    m_until.clear();

    for (auto& [kb, until] : m_kbs)
    {
        until.clear();
    }
}

void UpdateHolds::forget(const std::vector<fleet::PackageRef>& kbs)
{
    for (const auto& r : kbs)
    {
        m_kbs.erase(r.name);
    }
}

void UpdateHolds::expire(base::TimePoint now)
{
    const std::string day = today(now);

    if (m_until <= day)
    {
        m_until.clear();
    }

    for (auto& [kb, until] : m_kbs)
    {
        if (until <= day)
        {
            until.clear();
        }
    }
}

void UpdateHolds::undo(const UpdateHolds& before)
{
    for (auto& [kb, until] : m_kbs)
    {
        const auto it = before.m_kbs.find(kb);

        until = it == before.m_kbs.end() ? std::string() : it->second;
    }

    m_until = before.m_until; // m_written keeps both start dates
}

void UpdateHolds::settled()
{
    const auto matches = [](const auto& e)
    {
        return e.second.empty();
    };

    std::erase_if(m_kbs, matches);

    if (m_until.empty())
    {
        m_written.clear();
    }
    else
    {
        m_written = { startFor(m_until) };
    }
}

std::vector<std::string> UpdateHolds::held() const
{
    std::vector<std::string> out;

    for (const auto& [kb, until] : m_kbs)
    {
        if (!until.empty())
        {
            out.push_back(kb);
        }
    }

    return out;
}

void UpdateHolds::addFacts(Json* facts) const
{
    auto kbs = held();

    if (kbs.size() > OsUpdates::kMaxKbs)
    {
        kbs.resize(OsUpdates::kMaxKbs);
    }

    facts->set("os.updates_held", paused()      ? std::string("all")
                                  : kbs.empty() ? std::string("none")
                                                : Text::join(kbs, ", "));

    if (!paused() && kbs.empty())
    {
        return;
    }

    facts->set("os.updates_on_hold", "yes");
    facts->erase("os.updates_on_hold.reason");
}

std::map<std::string, std::string> UpdateHolds::values() const
{
    std::vector<std::string> lift;

    for (const auto& [kb, until] : m_kbs)
    {
        if (until.empty())
        {
            lift.push_back(kb);
        }
    }

    return
    {
        { "HIDE", Text::join(held(), ";") },
        { "SHOW", Text::join(lift, ";") },
        { "PAUSE", m_until.empty() ? std::string() : startFor(m_until) },
        { "OURS", Text::join(m_written, ";") }
    };
}

UpdateHolds UpdateHolds::read(std::string_view json)
{
    UpdateHolds holds;
    const auto parsed = Json::parse(json);

    if (!parsed || !parsed->isObject() || !(*parsed)["kbs"].isObject() || !(*parsed)["written"].isArray())
    {
        return holds;
    }

    const auto day = [](const Json& v)
    {
        return v.isString() && (v.asString().empty() || Packages::validDay(v.asString()));
    };

    for (const auto& [kb, until] : (*parsed)["kbs"].object())
    {
        if (!Packages::validKb(kb) || !day(until))
        {
            return {};
        }

        holds.m_kbs[kb] = until.asString();
    }

    for (const Json& w : (*parsed)["written"].array())
    {
        if (!day(w) || w.asString().empty())
        {
            return {};
        }

        holds.m_written.push_back(w.asString());
    }

    if (!day((*parsed)["until"]))
    {
        return {};
    }

    holds.m_until = (*parsed)["until"].asString();
    return holds;
}

std::string UpdateHolds::dump() const
{
    if (empty())
    {
        return {};
    }

    Json kbs = Json::Object{};
    Json written = Json::Array{};

    for (const auto& [kb, until] : m_kbs)
    {
        kbs.set(kb, until);
    }

    for (const std::string& w : m_written)
    {
        written.push(w);
    }

    return Json().set("kbs", kbs).set("until", m_until).set("written", written).dump();
}

} // namespace updraft::agent
