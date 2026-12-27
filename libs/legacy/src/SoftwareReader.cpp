#include "SoftwareReader.h"

#include "updraft/base/Json.h"
#include "updraft/legacy/State.h"
#include "updraft/model/AssignedRecord.h"

namespace updraft::legacy
{

void SoftwareReader::write(const State& s, base::Json* o)
{
    if (const std::string json = s.catalogues.toJson(); !json.empty())
    {
        o->set("catalogues", *base::Json::parse(json));
    }

    if (const std::string json = s.grants.toJson(); !json.empty())
    {
        o->set("grants", *base::Json::parse(json));
    }

    base::Json good = base::Json::Array{};
    base::Json chosen = base::Json::Object{};
    base::Json asked = base::Json::Object{};

    for (const std::string& hash : s.checked.good)
    {
        good.push(hash);
    }

    for (const auto& [id, c] : s.chosen)
    {
        chosen.set(id, base::Json().set("fleet", c.fleet).set("since", base::Time::toIso(c.since)));
    }

    for (const auto& [id, at] : s.asked)
    {
        asked.set(id, base::Time::toIso(at));
    }

    if (s.checked.since)
    {
        o->set("checked", base::Json()
                              .set("trust", s.checked.trust)
                              .set("since", base::Time::toIso(*s.checked.since))
                              .set("good", std::move(good)));
    }

    if (!s.chosen.empty())
    {
        o->set("chosen", std::move(chosen));
    }

    if (!s.asked.empty())
    {
        o->set("asked", std::move(asked));
    }

    if (!s.assigned.empty())
    {
        o->set("assigned", *base::Json::parse(s.assigned));
    }
}

bool SoftwareReader::read(const base::Json& o, State* s)
{
    if (o.contains("catalogues") && !s->catalogues.restore(o["catalogues"].dump()))
    {
        return false;
    }

    if (o.contains("grants") && !s->grants.restore(o["grants"].dump()))
    {
        return false;
    }

    for (const auto& [id, c] : o["chosen"].object())
    {
        const auto since = base::Time::parseIso(c["since"].asString());

        if (!Grant::validId(id) || !since)
        {
            return false;
        }

        s->chosen[id] = { c["fleet"].asBool(false), *since };
    }

    for (const auto& [id, at] : o["asked"].object())
    {
        if (const auto iso = base::Time::parseIso(at.asString()); iso && Grant::validId(id))
        {
            s->asked[id] = *iso;
        }
    }

    s->assigned = AssignedRecord::parse(o["assigned"].dump()).dump();
    s->checked.since = base::Time::parseIso(o["checked"]["since"].asString());
    s->checked.trust = o["checked"]["trust"].integer().value_or(-1);

    for (const base::Json& hash : o["checked"]["good"].array())
    {
        s->checked.good.insert(hash.asString());
    }

    return true;
}

} // namespace updraft::legacy
