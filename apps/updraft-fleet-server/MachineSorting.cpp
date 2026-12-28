#include "MachineSorting.h"

#include "Assignments.h"
#include "MachineAbout.h"
#include "updraft/base/Crypto.h"

#include <map>

using updraft::base::Crypto;
using updraft::base::Time;
using updraft::fleet::MachineCategories;
using updraft::fleet::SmartGroups;
using Json = updraft::base::Json;

namespace
{

const std::string kCategories = "machine-categories";
const std::string kGroups = "smart-groups";
const std::string kCategoriesPath = "/admin/machine-categories";
const std::string kValuesPath = kCategoriesPath + "/values";
const std::string kGroupsPath = "/admin/smart-groups";

}

MachineSorting::Answer MachineSorting::refuse(int status, const std::string& why)
{
    return { status, Json().set("message", why).set("ok", false) };
}

std::string MachineSorting::machines(int n)
{
    return n == 1 ? "1 machine has" : std::to_string(n) + " machines have";
}

bool MachineSorting::createTables(updraft::db::Database& db)
{
    return db.execute(
        "CREATE TABLE IF NOT EXISTS machine_sorting (name TEXT PRIMARY KEY, list TEXT NOT NULL, who TEXT NOT NULL, changed TEXT NOT NULL)");
}

MachineSorting::Kept MachineSorting::kept(updraft::db::Database& db, const std::string& name)
{
    const auto row = db.queryRow("SELECT list FROM machine_sorting WHERE name = ?", { name });
    const std::string text = row ? row->text(0) : std::string();

    return { Json::parse(text).value_or(Json()), Crypto::sha256Hex(text).substr(0, 16) };
}

MachineCategories MachineSorting::categories(updraft::db::Database& db)
{
    const Kept currentKept = kept(db, kCategories);

    return currentKept.list.isNull()
               ? MachineCategories::starting()
               : MachineCategories::parse(currentKept.list, nullptr).value_or(MachineCategories());
}

SmartGroups MachineSorting::groups(updraft::db::Database& db)
{
    return SmartGroups::parse(kept(db, kGroups).list, nullptr).value_or(SmartGroups());
}

bool MachineSorting::owns(const std::string& path)
{
    return path == kCategoriesPath || path == kValuesPath || path == kGroupsPath;
}

MachineSorting::Answer MachineSorting::handle(const std::string& method, const std::string& path, const Json& body,
                                              const std::string& who, const std::set<std::string>& known,
                                              const MayApprove& approves, TimePoint now) const
{
    if (path == kValuesPath)
    {
        return setValues(body, who, known, now);
    }

    if (path == kGroupsPath)
    {
        return method == "GET" ? showGroups() : changeGroups(body, who, approves, now);
    }

    return method == "GET" ? showCategories() : changeCategories(body, who, now);
}

MachineSorting::Answer MachineSorting::save(const std::string& name, const Json& list, const Json& revision,
                                            const std::string& who, TimePoint now) const
{
    if (revision.asString() != kept(m_db, name).revision)
    {
        return refuse(409, "Someone else changed them. Review them again.");
    }

    const bool ok = m_db.execute(
        "INSERT INTO machine_sorting(name, list, who, changed) VALUES (?,?,?,?) ON CONFLICT(name) DO UPDATE SET list = excluded.list, who = excluded.who, changed = excluded.changed",
        { name, list.dump(), who, Time::toIso(now) });

    return ok ? Answer{ 200, Json().set("revision", kept(m_db, name).revision).set("ok", true) }
              : refuse(500, m_db.lastError());
}

void MachineSorting::countTags(const std::vector<std::string>& tags, const MachineCategories& all, TagCounts* counts,
                               TagCounts* loose)
{
    for (const std::string& tag : tags)
    {
        if (all.owner(tag))
        {
            ++(all.value(tag) ? *counts : *loose)[tag];
        }
    }
}

MachineSorting::Answer MachineSorting::showCategories() const
{
    const MachineCategories all = categories(m_db);
    TagCounts counts;
    TagCounts loose;

    for (const auto& [id, about] : MachineAbout(m_db).all())
    {
        countTags(about.tags, all, &counts, &loose);
    }

    const auto object = [](const TagCounts& tagCounts)
    {
        Json json = Json::Object{};

        for (const auto& [tag, count] : tagCounts)
        {
            json.set(tag, count);
        }

        return json;
    };

    return
    {
        200, Json()
                 .set("categories", all.toJson())
                 .set("revision", kept(m_db, kCategories).revision)
                 .set("machines", object(counts))
                 .set("loose", object(loose))
                 .set("ok", true)
    };
}

void MachineSorting::countLost(const std::vector<std::string>& values, const MachineCategories& next,
                               std::map<std::string, int>* lost)
{
    for (const std::string& value : values)
    {
        if (!next.value(value))
        {
            ++(*lost)[value];
        }
    }
}

// Taking away a value takes nothing from the machines that have it, so they have to go first; and none may end up with
// two.
std::string MachineSorting::inTheWay(const MachineCategories& next) const
{
    const MachineCategories before = categories(m_db);
    std::map<std::string, int> left;
    std::map<std::string, int> twice;

    for (const auto& [id, about] : MachineAbout(m_db).all())
    {
        countLost(before.valuesIn(about.tags), next, &left);

        if (const std::string bad = next.problem(about.tags); !bad.empty())
        {
            ++twice[bad];
        }
    }

    if (!left.empty())
    {
        return machines(left.begin()->second) + " \"" + before.label(left.begin()->first) +
               "\". Give them another value first.";
    }

    if (!twice.empty())
    {
        return machines(twice.begin()->second) + " more than one of these values as tags, and " + twice.begin()->first +
               ". Remove the others first.";
    }

    for (const auto& layer :
         m_db.query("SELECT name FROM settings_layers WHERE scope = 'category'").value_or(updraft::db::Rows{}))
    {
        if (!next.value(layer.text(0)))
        {
            return "There are settings for \"" + before.label(layer.text(0)) + "\". Remove those first.";
        }
    }

    return {};
}

MachineSorting::Answer MachineSorting::changeCategories(const Json& body, const std::string& who, TimePoint now) const
{
    std::string why;
    const auto next = MachineCategories::parse(body["categories"], &why);

    if (!next)
    {
        return refuse(400, why);
    }

    if (why = inTheWay(*next); !why.empty())
    {
        return refuse(409, why);
    }

    const Answer answer = save(kCategories, next->toJson(), body["revision"], who, now);

    if (answer.status == 200)
    {
        m_audit.changed("machine-categories-changed", std::string(),
                        Json().set("categories", std::int64_t(next->all().size())), now);
    }

    return answer;
}

MachineSorting::Answer MachineSorting::setValues(const Json& body, const std::string& who,
                                                 const std::set<std::string>& known, TimePoint now) const
{
    const MachineCategories all = categories(m_db);
    std::vector<std::string> ids;

    for (const Json& m : body["machines"].array())
    {
        ids.push_back(m.asString());
    }

    if (ids.empty() || ids.size() > MachineAbout::kMaxMachines || !body["set"].isObject() || body["set"].size() == 0)
    {
        return refuse(
            400,
            "expected {\"machines\": [...], \"set\": {\"<category>\": \"<value>\"}}, at most 1000 machines at once");
    }

    for (const std::string& id : ids)
    {
        if (!known.contains(id))
        {
            return refuse(404, "unknown machine");
        }
    }

    std::string why;
    const auto change = MachineAbout::Change::toValues(body["set"], all, &why);

    if (!change)
    {
        return refuse(400, why);
    }

    if (!MachineAbout(m_db).change(ids, *change, all, who, now, &why))
    {
        return refuse(400, why);
    }

    m_audit.changed("machine-categories-set", ids.size() == 1 ? ids[0] : std::string(),
                    Json().set("set", body["set"]).set("machines", std::int64_t(ids.size())), now);
    return { 200, Json().set("ok", true) };
}

MachineSorting::Answer MachineSorting::showGroups() const
{
    return
    {
        200, Json().set("groups", groups(m_db).toJson()).set("revision", kept(m_db, kGroups).revision).set("ok", true)
    };
}

MachineSorting::Answer MachineSorting::changeGroups(const Json& body, const std::string& who,
                                                    const MayApprove& approves, TimePoint now) const
{
    std::string why;
    const auto next = SmartGroups::parse(body["groups"], &why);

    if (!next)
    {
        return refuse(400, why);
    }

    const SmartGroups before = groups(m_db);
    for (const std::string& id : Assignments::steering(m_db, before).smart)
    {
        const auto* was = before.find(id);
        const auto* is = next->find(id);

        if (!is)
        {
            return refuse(409, "\"" + (was ? was->name : id) + "\" is used by an assignment. End that first.");
        }

        if (!approves.may && (!was || was->where != is->where))
        {
            Json hint = approves.hint;
            return
            {
                403, hint.set("message", approves.refusal(Assignments::steeringRefusal(is->name))).set("ok", false)
            };
        }
    }

    const Answer answer = save(kGroups, next->toJson(), body["revision"], who, now);

    if (answer.status == 200)
    {
        m_audit.changed("smart-groups-changed", std::string(), Json().set("groups", std::int64_t(next->all().size())),
                        now);
    }

    return answer;
}
