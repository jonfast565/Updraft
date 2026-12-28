#include "updraft/model/SettingsKeeper.h"

#include "updraft/base/Text.h"
#include "updraft/model/SettingsFile.h"

#include <utility>

namespace updraft
{

using base::Json;
using base::Text;

Json SettingsKeeper::toJson(const Set& s)
{
    Json object = Json::Object{};

    for (const auto& [part, held] : s)
    {
        object.set(SettingsSchema::partName(part), Json().set("serial", held.serial).set("settings", held.settings));
    }

    return object;
}

SettingsKeeper::Set SettingsKeeper::fromJson(const Json& o)
{
    Set set;

    for (const Part p : SettingsSchema::parts())
    {
        const Json& one = o[SettingsSchema::partName(p)];
        const auto serial = one["serial"].integer();
        if (serial && SettingsSchema::problem(one["settings"], p).empty())
        {
            set[p] = { *serial, one["settings"] };
        }
    }

    return set;
}

SettingsKeeper SettingsKeeper::parse(std::string_view text)
{
    SettingsKeeper keeper;
    const Json parsed = Json::parse(text).value_or(Json());
    keeper.m_now = fromJson(parsed["now"]);
    keeper.m_before = fromJson(parsed["before"]);
    keeper.m_trial = parsed["trial"].asBool();
    keeper.m_starts = int(parsed["starts"].asInt());

    for (const Part p : SettingsSchema::parts())
    {
        if (const Json& one = parsed["refused"][SettingsSchema::partName(p)]; one.isObject())
        {
            keeper.m_refused[p] = { one["serial"].asInt(), one["why"].asString(), int(one["tries"].asInt()) };
        }
    }

    return keeper;
}

std::string SettingsKeeper::dump() const
{
    Json refused = Json::Object{};

    for (const auto& [part, r] : m_refused)
    {
        refused.set(SettingsSchema::partName(part),
                    Json().set("serial", r.serial).set("why", r.why).set("tries", r.tries));
    }

    return Json()
               .set("now", toJson(m_now))
               .set("before", toJson(m_before))
               .set("trial", m_trial)
               .set("starts", m_starts)
               .set("refused", refused)
               .dump(1) +
           "\n";
}

std::vector<std::string> SettingsKeeper::locksOf(const Json& own, std::string* why)
{
    std::vector<std::string> locks;
    const Json& list = own["locks"];

    if (!list.isNull() && !list.isArray())
    {
        *why = "locks must be a list of settings";
    }

    for (const Json& one : list.array())
    {
        if (SettingsSchema::validLock(one.asString()))
        {
            locks.push_back(one.asString());
        }
        else
        {
            *why =
                "locks: there is no setting '" + one.asString() + "'"; // a lock that holds nothing would be believed in
        }
    }

    return locks;
}

Json SettingsKeeper::over(const Json& own) const
{
    std::string ignored;
    const auto locks = locksOf(own, &ignored);
    Json all = own;

    for (const auto& [part, held] : m_now)
    {
        if (part != Part::Software)
        {
            all = SettingsSchema::overlay(all, held.settings, locks);
        }
    }

    return all;
}

AssignedSoftware::Items SettingsKeeper::assigned(const std::vector<std::string>& locks) const
{
    const auto it = m_now.find(Part::Software);

    if (it == m_now.end() || SettingsSchema::locked("assigned", locks))
    {
        return {};
    }

    return AssignedSoftware::parse(it->second.settings["assigned"], nullptr).value_or(AssignedSoftware::Items{});
}

std::vector<std::string> SettingsKeeper::denied() const
{
    std::vector<std::string> all;

    if (const auto it = m_now.find(Part::Software); it != m_now.end())
    {
        for (const Json& p : it->second.settings["declined"].array())
        {
            all.push_back(p.asString());
        }
    }

    return all;
}

bool SettingsKeeper::offer(const SettingsFile& f)
{
    if (f.serial <= serial(f.part))
    {
        return false;
    }

    if (f.part == Part::Software)
    {
        m_now[f.part] = { f.serial, f.settings };

        if (m_trial)
        {
            m_before[f.part] = m_now[f.part]; // going back to other settings changes nothing about it
        }

        return true;
    }

    const auto bad = m_refused.find(f.part);
    if (bad != m_refused.end() && bad->second.serial >= f.serial && bad->second.tries >= kTries)
    {
        return false;
    }

    if (!m_trial)
    {
        m_before = m_now; // while others are on trial, there is no telling yet whether they are any good
    }

    m_now[f.part] = { f.serial, f.settings };
    m_trial = true;
    m_starts = 0;
    return true;
}

void SettingsKeeper::refuse(const SettingsFile& f, const std::string& why)
{
    m_refused[f.part] = { f.serial, Text::leftUtf16(why, 200), kTries };
}

SettingsKeeper::Taken SettingsKeeper::take(const Json& files, const Trust& trust, std::string_view machine,
                                           base::TimePoint now, const Works& works)
{
    Taken taken;

    if (files.size() > SettingsSchema::parts().size())
    {
        return { false, { "ignored settings from the fleet server: there are more than there can be" } };
    }

    for (const Json& one : files.array())
    {
        std::string why;
        const auto opened =
            SettingsFile::open(one["file"].asString(), one["signature"].asString(), trust, machine, now, &why);

        if (!opened)
        {
            taken.trouble.push_back("ignored settings from the fleet server: " + why);
            continue;
        } // whose they are is unknown: nothing to refuse

        SettingsKeeper with = *this;

        if (!with.offer(*opened))
        {
            continue;
        }

        const bool software = opened->part == Part::Software; // it counts at once, and is nothing of the settings file

        if (!software && !works(with, &why))
        {
            taken.trouble.push_back("the fleet's settings can't be used here: " + why);
            refuse(*opened, why);
            continue;
        }

        *this = std::move(with);

        taken.restart = taken.restart || !software;
    }

    return taken;
}

bool SettingsKeeper::started()
{
    if (!m_trial || ++m_starts <= kStarts)
    {
        return false;
    }

    return undo("the agent did not reach the fleet server with them");
}

void SettingsKeeper::reached()
{
    if (!m_trial)
    {
        return;
    }

    m_trial = false;
    m_starts = 0;
    m_before.clear();

    const auto matches = [this](const auto& r)
    {
        return serial(r.first) >= r.second.serial;
    };

    std::erase_if(m_refused, matches);
}

bool SettingsKeeper::undo(const std::string& why)
{
    if (!m_trial)
    {
        return false;
    }

    for (const auto& [part, held] : m_now)
    {
        const auto it = m_before.find(part);
        if (it != m_before.end() && it->second.serial == held.serial)
        {
            continue;
        }

        Refused& refused = m_refused[part];
        refused = { held.serial, Text::leftUtf16(why, 200), refused.serial == held.serial ? refused.tries + 1 : 1 };
    }

    m_now = std::exchange(m_before, {});
    m_trial = false;
    m_starts = 0;
    return true;
}

std::int64_t SettingsKeeper::serial(Part part) const
{
    const auto it = m_now.find(part);

    return it == m_now.end() ? 0 : it->second.serial;
}

Json SettingsKeeper::seen(const std::vector<std::string>& locks) const
{
    Json json = Json()
                    .set("everyday", serial(Part::Everyday))
                    .set("protected", serial(Part::Protected))
                    .set("software", serial(Part::Software));

    if (m_trial)
    {
        json.set("trial", true);
    }

    Json refused = Json::Object{};

    for (const auto& [part, r] : m_refused)
    {
        refused.set(SettingsSchema::partName(part),
                    Json().set("serial", r.serial).set("why", r.why).set("final", r.tries >= kTries));
    }

    if (refused.size() > 0)
    {
        json.set("refused", refused);
    }

    if (!locks.empty())
    {
        Json list = Json::Array{};

        for (const std::string& l : locks)
        {
            list.push(l);
        }

        json.set("locks", list);
    }

    return json;
}

} // namespace updraft
