#include "Assignments.h"

#include "MachineAbout.h"
#include "MachineSorting.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/db/Transaction.h"
#include "updraft/model/AssignedSoftware.h"

#include <algorithm>
#include <iterator>

using updraft::AssignedSoftware;
using updraft::Catalog;
using updraft::Grant;
using updraft::base::Fs;
using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;
using updraft::fleet::SmartGroups;
using updraft::fleet::Verdict;

namespace
{

const std::string kPath = "/admin/assignments";
const std::string kRequests = "/admin/software-requests";

Assignments::Answer good(Json body = Json(Json::Object{}))
{
    return { 200, body.set("ok", true) };
}

std::string machines(std::size_t n)
{
    return n == 1 ? "1 machine" : std::to_string(n) + " machines";
}

}

Assignments::Answer Assignments::refuse(int status, const std::string& why)
{
    return { status, Json().set("message", why).set("ok", false) };
}

Json Assignments::words(const std::vector<std::string>& all)
{
    return Json(Json::Array(all.begin(), all.end()));
}

std::vector<std::string> Assignments::strings(const Json& list)
{
    std::vector<std::string> out;

    for (const Json& one : list.array())
    {
        out.push_back(one.asString());
    }

    return out;
}

std::vector<std::string> Assignments::strings(const std::string& text)
{
    const Json list = Json::parse(text).value_or(Json());

    return strings(list);
}

bool Assignments::createTables(updraft::db::Database& db)
{
    return db.execute(
               "CREATE TABLE IF NOT EXISTS assignments (id $ID, collection TEXT NOT NULL, packages TEXT NOT NULL, target TEXT NOT NULL, standing BIGINT NOT NULL, required BIGINT NOT NULL, who TEXT NOT NULL, made TEXT NOT NULL, asks BIGINT NOT NULL)") &&
           db.execute(
               "CREATE TABLE IF NOT EXISTS assignment_machines (assignment BIGINT NOT NULL, machine TEXT NOT NULL, number BIGINT NOT NULL, since TEXT NOT NULL, automatic BIGINT NOT NULL, done BIGINT NOT NULL, PRIMARY KEY (assignment, machine))") &&
           db.execute(
               "CREATE TABLE IF NOT EXISTS software_declined (machine TEXT NOT NULL, package TEXT NOT NULL, declined TEXT NOT NULL, PRIMARY KEY (machine, package))");
}

std::vector<Assignments::One> Assignments::load(updraft::db::Database& db)
{
    std::vector<One> all;

    for (
        const auto& r :
        db.query(
              "SELECT id, collection, packages, target, standing, required, who, made, asks FROM assignments ORDER BY id")
            .value_or(updraft::db::Rows{}))
    {
        const auto target = Selector::parse(Json::parse(r.text(3)).value_or(Json()), nullptr);
        if (target)
        {
            all.push_back(
            {
                r.integer(0), r.text(1), strings(r.text(2)), *target, r.integer(4) != 0, r.integer(5) != 0, r.text(6),
                r.text(7), r.integer(8)
            });
        }
    }

    return all;
}

std::optional<Assignments::One> Assignments::find(std::int64_t id) const
{
    for (One& a : load(m_db))
    {
        if (a.id == id)
        {
            return std::move(a);
        }
    }

    return std::nullopt;
}

std::vector<Assignments::Row> Assignments::rows(std::int64_t id) const
{
    std::vector<Row> all;

    for (
        const auto& r :
        m_db.query(
                "SELECT machine, since, number, automatic, done FROM assignment_machines WHERE assignment = ? ORDER BY machine",
                { id })
            .value_or(updraft::db::Rows{}))
    {
        all.push_back({ r.text(0), r.text(1), r.integer(2), r.integer(3) != 0, r.integer(4) != 0 });
    }

    return all;
}

std::map<std::string, Json> Assignments::all(updraft::db::Database& db, const std::string& only)
{
    const std::string mine = only.empty() ? "" : " AND machine = ?";
    const updraft::db::Params which = only.empty() ? updraft::db::Params{} : updraft::db::Params{ only };
    std::map<std::int64_t, One> by;

    for (One& a : load(db))
    {
        by.emplace(a.id, std::move(a));
    }

    std::map<std::string, AssignedSoftware::Items> items;

    for (const auto& r :
         db.query("SELECT assignment, machine, number FROM assignment_machines WHERE done = 0" + mine, which)
             .value_or(updraft::db::Rows{}))
    {
        const auto found = by.find(r.integer(0));

        if (found == by.end())
        {
            continue;
        }

        for (const std::string& p : found->second.packages)
        {
            auto& one = items[r.text(1)][p];
            one = { std::max(one.number, r.integer(2)), one.required || found->second.required };
        }
    }

    std::map<std::string, Json> out;

    for (auto& [machine, mine] : items)
    {
        while (mine.size() > AssignedSoftware::kMax)
        {
            mine.erase(std::prev(mine.end()));
        }

        out[machine].set("assigned", AssignedSoftware::toJson(mine));
    }

    std::map<std::string, Json> denied;

    for (const auto& r :
         db.query("SELECT machine, package FROM software_declined WHERE 1 = 1" + mine + " ORDER BY machine, package",
                  which)
             .value_or(updraft::db::Rows{}))
    {
        Json& list = denied.try_emplace(r.text(0), Json::Array{}).first->second;
        if (list.size() < 200)
        {
            list.push(r.text(1));
        }
    }

    for (auto& [machine, list] : denied)
    {
        out[machine].set("declined", std::move(list));
    }

    return out;
}

Assignments::Steering Assignments::steering(updraft::db::Database& db, const SmartGroups& groups)
{
    Steering steering;

    const auto conditions = groups.conditions();
    for (const One& a : load(db))
    {
        if (!a.standing)
        {
            continue;
        }

        steering.tags.merge(a.target.steeredBy(conditions));

        for (const auto* p : { &a.target.include, &a.target.except })
        {
            steering.smart.insert(p->smart.begin(), p->smart.end());
        }
    }

    return steering;
}

std::string Assignments::steeringRefusal(const std::string& what)
{
    return "\"" + what + "\" decides which software machines get. An admin changes it.";
}

Assignments::Fleet Assignments::fleet(TimePoint now) const
{
    Fleet fleet;

    const Json all = m_machines.machines(now, true);
    for (const Json& m : all["machines"].array())
    {
        fleet.machines.push_back({ m["id"].asString(), strings(m["host_groups"]), strings(m["tags"]), m["facts"] });
        fleet.reports[m["id"].asString()] = m;
    }

    return fleet;
}

std::optional<Catalog> Assignments::catalogue() const
{
    const auto text =
        m_updates.empty() ? std::nullopt : Fs::readFile(m_updates + '/' + Catalog::kName, Catalog::kMaxBytes);

    return text ? Catalog::parse(*text, nullptr) : std::nullopt;
}

Assignments::Reach Assignments::reach(const Selector& s, const Fleet& f) const
{
    const auto conditions = MachineSorting::groups(m_db).conditions();
    Reach reach;

    for (const auto& m : f.machines)
    {
        const Verdict verdict = s.matches(m, conditions);
        if (verdict == Verdict::Pass)
        {
            reach.yes.push_back(m.id);
        }
        else if (verdict == Verdict::Fail)
        {
            reach.no.insert(m.id);
        }
        else
        {
            ++reach.unknown;
        }
    }

    return reach;
}

// Unknown when the machine doesn't tell: then nothing says that it is missing. What it said about an earlier number no
// longer counts.
Assignments::State Assignments::stateOf(const std::string& package, const Json& report, const Row& row)
{
    for (const Json& p : report["software"]["packages"].array())
    {
        if (p["id"].asString() == package)
        {
            return { "has", {} };
        }
    }

    for (const Json& p : report["products"].array())
    {
        if (p["product"].asString() == package && !p["installed"].asString().empty())
        {
            return { "has", {} };
        }
    }

    if (!report["software"].isObject())
    {
        return { "unknown", {} };
    }

    if (row.done)
    {
        return { "missing", "removed" };
    }

    const Json& one = report["software"]["missing"][package];

    return { "missing", one["number"].asInt() >= row.number ? one["why"].asString() : std::string() };
}

// Rises even when the database was set back: machines remember the last one.
std::int64_t Assignments::nextNumber(TimePoint now) const
{
    const auto row = m_db.queryRow("SELECT MAX(number) FROM assignment_machines");

    return std::max<std::int64_t>(std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count(),
                                  row ? row->integer(0) + 1 : 1);
}

bool Assignments::give(std::int64_t id, const std::vector<std::string>& to, bool automatic, TimePoint now) const
{
    const std::int64_t number = nextNumber(now);

    const auto matches = [&](const std::string& m)
    {
        return m_db.execute(
            "INSERT INTO assignment_machines(assignment, machine, number, since, automatic, done) VALUES (?,?,?,?,?,0) ON CONFLICT(assignment, machine) DO NOTHING",
            { id, m, number, Time::toIso(now), std::int64_t(automatic) });
    };

    return std::ranges::all_of(to, matches);
}

bool Assignments::owns(const std::string& path)
{
    return path == kPath || path.starts_with(kPath + '/') || path.starts_with(kRequests + '/');
}

Assignments::Answer Assignments::handle(const std::string& method, const std::string& path, const Json& body,
                                        const std::string& who, TimePoint now) const
{
    const auto number = [](const std::string& text)
    {
        std::int64_t n = 0;

        return Text::toInt64(text, &n) ? n : 0;
    };

    if (path.starts_with(kRequests + '/'))
    {
        return answerRequest(number(path.substr(kRequests.size() + 1)), body, who, now);
    }

    if (path == kPath)
    {
        return method == "GET" ? list(now) : create(body, who, now);
    }

    const auto parts = Text::split(path.substr(kPath.size() + 1), '/');

    if (parts[0] == "preview")
    {
        return preview(body, now);
    }

    const std::int64_t id = number(parts[0]);

    if (parts.size() == 1)
    {
        return method == "DELETE" ? end(id, now) : one(id, now);
    }

    return parts[1] == "confirm" ? confirm(id, body, now)
           : parts[1] == "retry" ? retry(id, now)
                                 : refuse(404, "not found");
}

void Assignments::count(const One& assignment, const Row& row, const Json* report, Counts* counts, Json* list)
{
    std::int64_t gone = 0;
    std::int64_t unsure = 0;

    for (const std::string& package : assignment.packages)
    {
        const State state = report ? stateOf(package, *report, row) : State{ "unknown", {} };

        gone += *state.name == 'm';
        unsure += *state.name == 'u';

        if (list && list->size() < kMostRows)
        {
            list->push(Json()
                           .set("machine", row.machine)
                           .set("package", package)
                           .set("state", state.name)
                           .set("why", state.why));
        }
    }

    if (gone)
    {
        ++counts->missing;
        return;
    }

    ++(unsure ? counts->unknown : counts->has);
}

Json Assignments::describe(const One& assignment, const Fleet& snapshot, bool withRows) const
{
    Counts counts;
    Json list = Json::Array{};
    const auto mine = rows(assignment.id);

    for (const Row& row : mine)
    {
        const auto report = snapshot.reports.find(row.machine);

        count(assignment, row, report == snapshot.reports.end() ? nullptr : &report->second, &counts,
              withRows ? &list : nullptr);
    }

    Json json = Json()
                    .set("id", assignment.id)
                    .set("packages", words(assignment.packages))
                    .set("target", assignment.target.toJson())
                    .set("standing", assignment.standing)
                    .set("required", assignment.required)
                    .set("by", assignment.by)
                    .set("at", assignment.at);

    if (!assignment.collection.empty())
    {
        json.set("collection", assignment.collection);
    }

    if (assignment.asks > 0)
    {
        json.set("asks", assignment.asks);
    }

    json.set("machines", std::int64_t(mine.size()))
        .set("has", counts.has)
        .set("missing", counts.missing)
        .set("unknown", counts.unknown);

    if (withRows)
    {
        json.set("rows", std::move(list));
    }

    return json;
}

Assignments::Answer Assignments::list(TimePoint now) const
{
    const Fleet currentFleet = fleet(now);
    Json all = Json::Array{};

    for (const One& a : load(m_db))
    {
        all.push(describe(a, currentFleet, false));
    }

    return good(Json().set("assignments", std::move(all)));
}

Assignments::Answer Assignments::one(std::int64_t id, TimePoint now) const
{
    const auto found = find(id);

    return found ? good(describe(*found, fleet(now), true)) : refuse(404, "there is no such assignment");
}

std::string Assignments::selectorProblem(const Selector& selector) const
{
    const auto groups = MachineSorting::groups(m_db);

    const auto isUnknown = [&](const std::string& id)
    {
        return !groups.find(id);
    };

    for (const auto* part : { &selector.include, &selector.except })
    {
        const auto unknown = std::ranges::find_if(part->smart, isUnknown);
        if (unknown != part->smart.end())
        {
            return "There is no smart group \"" + *unknown + "\".";
        }
    }

    return {};
}

Assignments::Answer Assignments::preview(const Json& body, TimePoint now) const
{
    std::string why;
    const auto parsed = Selector::parse(body["target"], &why);

    if (!parsed || !(why = selectorProblem(*parsed)).empty())
    {
        return refuse(400, why);
    }

    const Reach currentReach = reach(*parsed, fleet(now));

    return good(Json().set("machines", words(currentReach.yes)).set("undetermined", currentReach.unknown));
}

std::string Assignments::choosePackages(const Catalog& catalog, const Json& packages, One* assignment)
{
    const auto hasId = [&](const Catalog::Collection& collection)
    {
        return collection.id == assignment->collection;
    };

    const auto found = std::ranges::find_if(catalog.collections, hasId);

    if (!assignment->collection.empty() && found == catalog.collections.end())
    {
        return "There is no such collection.";
    }

    auto& chosen = assignment->packages;
    chosen = assignment->collection.empty() ? strings(packages) : found->packages;

    std::ranges::sort(chosen);
    chosen.erase(std::unique(chosen.begin(), chosen.end()), chosen.end());

    if (chosen.empty() || chosen.size() > AssignedSoftware::kMax)
    {
        return "Say which software.";
    }

    for (const std::string& package : chosen)
    {
        if (!catalog.find(package))
        {
            return "\"" + Text::leftUtf16(package, 80) + "\" is not in the catalogue.";
        }
    }

    return {};
}

Assignments::Answer Assignments::add(const One& assignment, const std::vector<std::string>& reached,
                                     const std::string& who, TimePoint now) const
{
    updraft::db::Transaction tx(m_db);
    const auto id = m_db.insert(
        "INSERT INTO assignments(collection, packages, target, standing, required, who, made, asks) VALUES (?,?,?,?,?,?,?,0)",
        {
            assignment.collection, words(assignment.packages).dump(), assignment.target.toJson().dump(),
            std::int64_t(assignment.standing), std::int64_t(assignment.required), who, Time::toIso(now)
        });

    if (!id || !give(*id, reached, false, now) || !tx.commit())
    {
        return refuse(500, m_db.lastError());
    }

    m_audit.changed("software-assigned", std::to_string(*id),
                    Json()
                        .set("packages", words(assignment.packages))
                        .set("target", assignment.target.toJson())
                        .set("machines", std::int64_t(reached.size()))
                        .set("standing", assignment.standing)
                        .set("required", assignment.required),
                    now);
    return good(Json().set("id", *id).set("machines", std::int64_t(reached.size())));
}

Assignments::Answer Assignments::create(const Json& body, const std::string& who, TimePoint now) const
{
    std::string why;
    const auto parsed = Selector::parse(body["target"], &why);

    if (!parsed || !(why = selectorProblem(*parsed)).empty())
    {
        return refuse(400, why);
    }

    One assignment;
    assignment.target = *parsed;
    assignment.standing = body["standing"].asBool();
    assignment.required = body["required"].asBool();
    assignment.collection = body["collection"].asString();

    if (assignment.required && !assignment.standing)
    {
        return refuse(400, "Only a standing assignment can be required.");
    }

    const auto catalog = catalogue();

    if (!catalog)
    {
        return refuse(409, "This server has no software catalogue yet.");
    }

    if (why = choosePackages(*catalog, body["packages"], &assignment); !why.empty())
    {
        return refuse(400, why);
    }

    if (load(m_db).size() >= kMax)
    {
        return refuse(409, "There are too many assignments. End some first.");
    }

    const Reach matching = reach(assignment.target, fleet(now));

    if (matching.yes.empty() && !assignment.standing)
    {
        return refuse(409, "No machine matches.");
    }

    if (!body["reach"].integer() || std::int64_t(matching.yes.size()) > *body["reach"].integer())
    {
        return refuse(409, "It would reach " + machines(matching.yes.size()) + " now. Look again.");
    }

    return add(assignment, matching.yes, who, now);
}

Assignments::Answer Assignments::confirm(std::int64_t id, const Json& body, TimePoint now) const
{
    const auto found = find(id);

    if (!found || !found->standing)
    {
        return refuse(404, "there is no such assignment");
    }

    std::vector<std::string> fresh;

    const auto had = rows(id);
    const Reach currentReach = reach(found->target, fleet(now));
    for (const std::string& m : currentReach.yes)
    {
        const auto hasMachine = [&](const Row& h)
        {
            return h.machine == m;
        };

        if (std::ranges::none_of(had, hasMachine))
        {
            fresh.push_back(m);
        }
    }

    if (!body["reach"].integer() || std::int64_t(fresh.size()) > *body["reach"].integer())
    {
        return refuse(409, "It would reach " + machines(fresh.size()) + " more now. Look again.");
    }

    updraft::db::Transaction tx(m_db);
    if (!give(id, fresh, false, now) || !m_db.execute("UPDATE assignments SET asks = 0 WHERE id = ?", { id }) ||
        !tx.commit())
    {
        return refuse(500, m_db.lastError());
    }

    m_audit.changed("assignment-confirmed", std::to_string(id), Json().set("machines", std::int64_t(fresh.size())),
                    now);
    return good(Json().set("machines", std::int64_t(fresh.size())));
}

// Only the machines that lack something: the others have nothing to do again.
Assignments::Answer Assignments::retry(std::int64_t id, TimePoint now) const
{
    const auto found = find(id);

    if (!found)
    {
        return refuse(404, "there is no such assignment");
    }

    const Fleet currentFleet = fleet(now);
    const std::int64_t number = nextNumber(now);
    std::int64_t n = 0;

    for (const Row& r : rows(id))
    {
        const auto report = currentFleet.reports.find(r.machine);

        const auto matches = [&](const std::string& p)
        {
            return *stateOf(p, report->second, r).name == 'm';
        };

        const bool lacks = report != currentFleet.reports.end() && std::ranges::any_of(found->packages, matches);
        if (!lacks)
        {
            continue;
        }

        if (!m_db.execute("UPDATE assignment_machines SET number = ?, done = 0 WHERE assignment = ? AND machine = ?",
                          { number, id, r.machine }))
        {
            return refuse(500, m_db.lastError());
        }

        ++n;
    }

    m_audit.changed("assignment-tried-again", std::to_string(id), Json().set("machines", n), now);
    return good(Json().set("machines", n));
}

Assignments::Answer Assignments::end(std::int64_t id, TimePoint now) const
{
    const auto found = find(id);

    if (!found)
    {
        return refuse(404, "there is no such assignment");
    }

    updraft::db::Transaction tx(m_db);
    if (!m_db.execute("DELETE FROM assignment_machines WHERE assignment = ?", { id }) ||
        !m_db.execute("DELETE FROM assignments WHERE id = ?", { id }) || !tx.commit())
    {
        return refuse(500, m_db.lastError());
    }

    m_audit.changed("assignment-ended", std::to_string(id), Json().set("packages", words(found->packages)), now);
    return good();
}

Assignments::Answer Assignments::answerRequest(std::int64_t id, const Json& body, const std::string& who,
                                               TimePoint now) const
{
    const auto row = m_db.queryRow("SELECT machine, package FROM software_requests WHERE id = ?", { id });

    if (!row)
    {
        return refuse(404, "Somebody else answered it meanwhile.");
    }

    if (!body["approve"].isBool())
    {
        return refuse(400, "expected {\"approve\": true or false}");
    }

    const std::string machine = row->text(0);
    const std::string package = row->text(1);
    const bool yes = body["approve"].asBool();

    const auto catalog = yes ? catalogue() : std::nullopt;
    if (yes && (!catalog || !catalog->find(package)))
    {
        return refuse(409, "It is no longer in the catalogue.");
    }

    updraft::db::Transaction tx(m_db);
    bool ok = m_db.execute("DELETE FROM software_requests WHERE id = ?", { id });

    if (yes)
    {
        Selector selector;
        selector.include.machines = { machine };
        const auto made = m_db.insert(
            "INSERT INTO assignments(collection, packages, target, standing, required, who, made, asks) VALUES ('',?,?,0,0,?,?,0)",
            { words({ package }).dump(), selector.toJson().dump(), who, Time::toIso(now) });

        ok = ok && made && give(*made, { machine }, false, now);
    }
    else
    {
        ok =
            ok &&
            m_db.execute(
                "INSERT INTO software_declined(machine, package, declined) VALUES (?,?,?) ON CONFLICT(machine, package) DO UPDATE SET declined = excluded.declined",
                { machine, package, Time::toIso(now) });
    }

    if (!ok || !tx.commit())
    {
        return refuse(500, m_db.lastError());
    }

    m_audit.changed(yes ? "software-request-approved" : "software-request-declined", package,
                    Json().set("machine", machine), now);
    return good();
}

bool Assignments::tick(TimePoint now) const
{
    const auto all = load(m_db);

    const bool idle = all.empty() && !m_db.queryRow("SELECT id FROM software_requests LIMIT 1") &&
                      !m_db.queryRow("SELECT machine FROM software_declined LIMIT 1");
    if (idle)
    {
        return false;
    }

    const Fleet currentFleet = fleet(now);
    bool changed = forgetSettled(currentFleet, now);

    const auto matches = [](const One& a)
    {
        return !a.collection.empty();
    };

    const bool collections = std::ranges::any_of(all, matches);
    const auto catalog = collections ? catalogue() : std::nullopt;
    for (const One& a : all)
    {
        const auto made = Time::parseIso(a.at);
        if (!a.standing && made && now - *made > std::chrono::days(kKeptDays))
        {
            changed = (m_db.execute("DELETE FROM assignment_machines WHERE assignment = ?", { a.id }) &&
                       m_db.execute("DELETE FROM assignments WHERE id = ?", { a.id })) ||
                      changed;
            continue;
        }

        if (catalog && a.standing && !a.collection.empty())
        {
            changed = refreshPackages(a, *catalog) || changed;
        }

        changed = (a.standing ? follow(a, currentFleet, now) : settle(a, currentFleet)) || changed;
    }

    return changed;
}

bool Assignments::refreshPackages(const One& a, const Catalog& c) const
{
    for (const auto& one : c.collections)
    {
        if (one.id != a.collection)
        {
            continue;
        }

        auto now = one.packages;

        std::ranges::sort(now);
        return now != a.packages &&
               m_db.execute("UPDATE assignments SET packages = ? WHERE id = ?", { words(now).dump(), a.id });
    }

    return false; // the collection is gone: what was assigned stays until somebody ends it
}

bool Assignments::follow(const One& a, const Fleet& f, TimePoint now) const
{
    const Reach currentReach = reach(a.target, f);
    const auto had = rows(a.id);
    bool changed = false;
    std::size_t lately = 0;

    for (const Row& h : had)
    {
        const auto since = Time::parseIso(h.since);

        lately += h.automatic && since && now - *since < std::chrono::hours(24);

        if (currentReach.no.contains(h.machine))
        {
            changed = m_db.execute("DELETE FROM assignment_machines WHERE assignment = ? AND machine = ?",
                                   { a.id, h.machine }) ||
                      changed;
        }
    }

    std::vector<std::string> fresh;

    for (const std::string& m : currentReach.yes)
    {
        const auto hasMachine = [&](const Row& h)
        {
            return h.machine == m;
        };

        if (std::ranges::none_of(had, hasMachine))
        {
            fresh.push_back(m);
        }
    }

    const bool ask = !fresh.empty() && fresh.size() + lately > std::max(kFewMachines, f.machines.size() / 5);

    const std::int64_t asks = ask ? std::int64_t(fresh.size()) : 0;
    if (asks != a.asks)
    {
        changed = m_db.execute("UPDATE assignments SET asks = ? WHERE id = ?", { asks, a.id }) || changed;

        if (a.asks == 0)
        {
            m_audit.changed("assignment-asks", std::to_string(a.id), Json().set("machines", asks), now);
        }
    }

    if (ask || fresh.empty())
    {
        return changed;
    }

    if (!give(a.id, fresh, true, now))
    {
        return changed;
    }

    m_audit.changed("assignment-grew", std::to_string(a.id), Json().set("machines", std::int64_t(fresh.size())), now);
    return true;
}

// Once everything is there, or somebody there took it off again, the machine need not hear of it any more.
bool Assignments::settle(const One& a, const Fleet& f) const
{
    bool changed = false;

    for (const Row& r : rows(a.id))
    {
        const auto report = f.reports.find(r.machine);

        if (r.done || report == f.reports.end())
        {
            continue;
        }

        const auto matches = [&](const std::string& p)
        {
            const State state = stateOf(p, report->second, r);

            return *state.name == 'h' || state.why == "removed";
        };

        const bool over = std::ranges::all_of(a.packages, matches);
        if (over)
        {
            changed = m_db.execute("UPDATE assignment_machines SET done = 1 WHERE assignment = ? AND machine = ?",
                                   { a.id, r.machine }) ||
                      changed;
        }
    }

    return changed;
}

bool Assignments::forgetSettled(const Fleet& f, TimePoint now) const
{
    bool changed = false;

    for (const auto& r : m_db.query("SELECT id, machine, package FROM software_requests").value_or(updraft::db::Rows{}))
    {
        const auto report = f.reports.find(r.text(1));
        if (report != f.reports.end() && *stateOf(r.text(2), report->second, {}).name == 'h')
        {
            changed = m_db.execute("DELETE FROM software_requests WHERE id = ?", { r.integer(0) }) || changed;
        }
    }

    const std::string old = Time::toIso(now - std::chrono::days(kKeptDays));

    if (!m_db.queryRow("SELECT machine FROM software_declined WHERE declined < ? LIMIT 1", { old }))
    {
        return changed;
    }

    return m_db.execute("DELETE FROM software_declined WHERE declined < ?", { old }) || changed;
}
