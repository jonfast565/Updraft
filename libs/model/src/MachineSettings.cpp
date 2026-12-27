#include "updraft/model/MachineSettings.h"

#include "updraft/base/Text.h"
#include "updraft/model/MachineKey.h"

#include <algorithm>
#include <utility>

namespace updraft
{

using base::Json;
using base::Text;
using base::Time;

// ---- one signed file ------------------------------------------------------------------------------------------------------------

std::string SettingsFile::dump() const
{
    return Json()
               .set("format", 1)
               .set("part", SettingsSchema::partName(part))
               .set("serial", serial)
               .set("machine", machine)
               .set("issued", Time::toIso(issued))
               .set("settings", settings)
               .dump(1) +
           "\n";
}

const char* SettingsFile::rightFor(Part part)
{
    return part == Part::Everyday    ? Right::kSettings
           : part == Part::Protected ? Right::kProtectedSettings
                                     : Right::kSoftware;
}

std::optional<SettingsFile> SettingsFile::parse(std::string_view json, std::string* why)
{
    const auto fail = [why](const std::string& reason)
    {
        if (why)
        {
            *why = reason;
        }

        return std::nullopt;
    };

    const auto o = json.size() <= kMaxBytes ? Json::parse(json) : std::nullopt;

    if (!o || !o->isObject() || o->size() != 6 || (*o)["format"].integer() != 1)
    {
        return fail("that is no settings file");
    }

    SettingsFile f;
    const auto& parts = SettingsSchema::parts();
    const auto part = std::find_if(parts.begin(), parts.end(),
                                   [&](Part p)
                                   {
                                       return (*o)["part"].asString() == SettingsSchema::partName(p);
                                   });

    if (part == parts.end())
    {
        return fail("part must be everyday, protected or software");
    }

    f.part = *part;
    const auto serial = (*o)["serial"].integer();
    const auto issued = Time::parseIso((*o)["issued"].asString());
    f.machine = (*o)["machine"].asString();

    if (!serial || *serial < 1 || !issued || !MachineKey::validId(f.machine))
    {
        return fail("settings need a serial, a time and a machine");
    }

    f.serial = *serial;
    f.issued = *issued;
    f.settings = (*o)["settings"];

    if (const std::string bad = SettingsSchema::problem(f.settings, f.part); !bad.empty())
    {
        return fail(bad);
    }

    return f;
}

std::optional<SettingsFile> SettingsFile::open(std::string_view json, std::string_view sigFile, const Trust& trust,
                                               std::string_view machine, base::TimePoint now, std::string* why)
{
    // Whether anyone who may sign settings did, before a word of it is read; then whether they may set this part.
    std::string first;
    bool approvedByOne = false;

    for (const Part p : SettingsSchema::parts())
    {
        const std::string bad = trust.verify(DocumentKind::Settings, rightFor(p), json, sigFile, machine, now);
        if (bad.empty())
        {
            approvedByOne = true;
        }
        else if (first.empty())
        {
            first = bad;
        }
    }

    if (!approvedByOne)
    {
        if (why)
        {
            *why = first;
        }

        return std::nullopt;
    }

    auto f = parse(json, why);

    if (!f)
    {
        return std::nullopt;
    }

    const std::string bad = trust.verify(DocumentKind::Settings, rightFor(f->part), json, sigFile, machine, now);
    if (!bad.empty() || f->machine != machine)
    {
        if (why)
        {
            *why = bad.empty() ? "these settings are for another machine" : bad;
        }

        return std::nullopt;
    }

    return f;
}

// ---- what a machine keeps -------------------------------------------------------------------------------------------------------

Json SettingsKeeper::toJson(const Set& s)
{
    Json o = Json::Object{};

    for (const auto& [part, held] : s)
    {
        o.set(SettingsSchema::partName(part), Json().set("serial", held.serial).set("settings", held.settings));
    }

    return o;
}

SettingsKeeper::Set SettingsKeeper::fromJson(const Json& o)
{
    Set s;

    for (const Part p : SettingsSchema::parts())
    {
        const Json& one = o[SettingsSchema::partName(p)];
        const auto serial = one["serial"].integer();
        if (serial && SettingsSchema::problem(one["settings"], p).empty())
        {
            s[p] = { *serial, one["settings"] };
        }
    }

    return s;
}

SettingsKeeper SettingsKeeper::parse(std::string_view text)
{
    SettingsKeeper k;
    const Json o = Json::parse(text).value_or(Json());
    k.m_now = fromJson(o["now"]);
    k.m_before = fromJson(o["before"]);
    k.m_trial = o["trial"].asBool();
    k.m_starts = int(o["starts"].asInt());

    for (const Part p : SettingsSchema::parts())
    {
        if (const Json& r = o["refused"][SettingsSchema::partName(p)]; r.isObject())
        {
            k.m_refused[p] = { r["serial"].asInt(), r["why"].asString(), int(r["tries"].asInt()) };
        }
    }

    return k;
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
    Taken t;

    if (files.size() > SettingsSchema::parts().size())
    {
        return { false, { "ignored settings from the fleet server: there are more than there can be" } };
    }

    for (const Json& one : files.array())
    {
        std::string why;
        const auto f =
            SettingsFile::open(one["file"].asString(), one["signature"].asString(), trust, machine, now, &why);

        if (!f)
        {
            t.trouble.push_back("ignored settings from the fleet server: " + why);
            continue;
        } // whose they are is unknown: nothing to refuse

        SettingsKeeper with = *this;

        if (!with.offer(*f))
        {
            continue;
        }

        const bool software = f->part == Part::Software; // it counts at once, and is nothing of the settings file

        if (!software && !works(with, &why))
        {
            t.trouble.push_back("the fleet's settings can't be used here: " + why);
            refuse(*f, why);
            continue;
        }

        *this = std::move(with);
        t.restart = t.restart || !software;
    }

    return t;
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
    std::erase_if(m_refused,
                  [this](const auto& r)
                  {
                      return serial(r.first) >= r.second.serial;
                  });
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

        Refused& r = m_refused[part];
        r = { held.serial, Text::leftUtf16(why, 200), r.serial == held.serial ? r.tries + 1 : 1 };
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
    Json o = Json()
                 .set("everyday", serial(Part::Everyday))
                 .set("protected", serial(Part::Protected))
                 .set("software", serial(Part::Software));

    if (m_trial)
    {
        o.set("trial", true);
    }

    Json refused = Json::Object{};

    for (const auto& [part, r] : m_refused)
    {
        refused.set(SettingsSchema::partName(part),
                    Json().set("serial", r.serial).set("why", r.why).set("final", r.tries >= kTries));
    }

    if (refused.size() > 0)
    {
        o.set("refused", refused);
    }

    if (!locks.empty())
    {
        Json list = Json::Array{};

        for (const std::string& l : locks)
        {
            list.push(l);
        }

        o.set("locks", list);
    }

    return o;
}

} // namespace updraft
