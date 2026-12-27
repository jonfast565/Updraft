#include "SettingsDesk.h"
#include "SystemStore.h"

#include "Assignments.h"
#include "FleetFields.h"
#include "MachineAbout.h"
#include "MachineSorting.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <set>

using updraft::SettingsFile;
using updraft::SettingsSchema;
using updraft::base::Crypto;
using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;

namespace
{

const auto& kParts = SettingsSchema::parts();

Json note(const std::string& why)
{
    return Json().set("message", why).set("ok", false);
}

Json words(const std::vector<std::string>& all)
{
    Json out = Json::Array{};

    for (const std::string& w : all)
    {
        out.push(w);
    }

    return out;
}

std::string column(SettingsSchema::Part p)
{
    return SettingsSchema::partName(p);
}

}

bool SettingsDesk::createTables(updraft::db::Database& db)
{
    return db.execute(
               "CREATE TABLE IF NOT EXISTS settings_layers (scope TEXT NOT NULL, name TEXT NOT NULL, place BIGINT NOT NULL, settings TEXT NOT NULL, who TEXT NOT NULL, changed TEXT NOT NULL, PRIMARY KEY (scope, name))") &&
           db.execute(
               "CREATE TABLE IF NOT EXISTS settings_files (machine TEXT NOT NULL, part TEXT NOT NULL, serial BIGINT NOT NULL, file TEXT NOT NULL, signature TEXT NOT NULL, PRIMARY KEY (machine, part))") &&
           db.execute(
               "CREATE TABLE IF NOT EXISTS settings_seen (machine TEXT PRIMARY KEY, host_groups TEXT NOT NULL, seen TEXT NOT NULL)");
}

// ---- layers ---------------------------------------------------------------------------------------------------------------------

std::vector<SettingsDesk::Layer> SettingsDesk::layers() const
{
    std::vector<Layer> all;

    for (const auto& r :
         m_db.query("SELECT scope, name, settings, who, changed, place FROM settings_layers ORDER BY place, name")
             .value_or(updraft::db::Rows{}))
    {
        all.push_back(
        {
            r.text(0), r.text(1), Json::parse(r.text(2)).value_or(Json(Json::Object{})), r.text(3), r.text(4),
            r.integer(5)
        });
    }

    std::map<std::string, std::int64_t> order;

    const auto categories = MachineSorting::categories(m_db);
    for (const auto& c : categories.all())
    {
        for (const auto& v : c.values)
        {
            order[c.tag(v)] = std::int64_t(order.size());
        }
    }

    for (Layer& l : all)
    {
        if (l.scope == "category")
        {
            l.place = order[l.name];
        }
    }

    const auto rank = [](const Layer& l)
    {
        return std::pair(l.scope == "fleet"      ? 0
                         : l.scope == "category" ? 1
                         : l.scope == "group"    ? 2
                                                 : 3,
                         l.scope == "category" ? l.place : 0);
    };

    std::stable_sort(all.begin(), all.end(),
                     [&](const Layer& a, const Layer& b)
                     {
                         return rank(a) < rank(b);
                     });
    return all;
}

SettingsDesk::Plan SettingsDesk::plan(const std::string& only) const
{
    Plan p
    {
        layers(),
        {},
        Assignments::all(m_db, only)
    };

    const auto categories = MachineSorting::categories(m_db);
    for (const auto& [id, about] : MachineAbout(m_db).all())
    {
        if (auto values = categories.valuesIn(about.tags); !values.empty())
        {
            p.categories[id] = std::move(values);
        }
    }

    return p;
}

std::vector<std::string> SettingsDesk::Plan::categoriesOf(const std::string& machine) const
{
    const auto it = categories.find(machine);
    return it == categories.end() ? std::vector<std::string>() : it->second;
}

std::vector<const SettingsDesk::Layer*> SettingsDesk::Plan::of(const std::string& machine,
                                                               const std::vector<std::string>& groups) const
{
    const auto among = [](const std::vector<std::string>& all, const std::string& one)
    {
        return std::find(all.begin(), all.end(), one) != all.end();
    };

    const auto values = categoriesOf(machine);
    std::vector<const Layer*> mine;

    for (const Layer& l : layers)
    {
        if (l.scope == "fleet" || (l.scope == "machine" && l.name == machine) ||
            (l.scope == "group" && among(groups, l.name)) || (l.scope == "category" && among(values, l.name)))
        {
            mine.push_back(&l);
        }
    }

    return mine;
}

Json SettingsDesk::Plan::wanted(const std::string& machine, const std::vector<std::string>& groups, Part part) const
{
    Json merged = Json::Object{}, out = Json::Object{};

    for (const Layer* l : of(machine, groups))
    {
        merged = SettingsSchema::overlay(merged, l->settings);
    }

    if (const auto values = categoriesOf(machine); !values.empty())
    {
        merged.set("categories", words(values));
    }

    if (const auto it = software.find(machine); it != software.end())
    {
        for (const auto& [path, value] : it->second.object())
        {
            merged.set(path, value);
        }
    }

    for (const auto* e : SettingsSchema::in(merged))
    {
        if (e->part == part)
        {
            SettingsSchema::set(&out, e->path, SettingsSchema::at(merged, e->path));
        }
    }

    return out;
}

SettingsDesk::Answer SettingsDesk::list(TimePoint now) const
{
    Json all = Json::Array{};

    for (const Layer& l : layers())
    {
        all.push(Json()
                     .set("scope", l.scope)
                     .set("name", l.name)
                     .set("settings", l.settings)
                     .set("by", l.by)
                     .set("at", l.at));
    }

    return
    {
        200, Json()
                 .set("layers", std::move(all))
                 .set("waiting", std::int64_t(waiting(now).body["files"].size()))
                 .set("ok", true)
    };
}

SettingsDesk::Answer SettingsDesk::reorder(const Json& order, TimePoint now)
{
    std::set<std::string> groups, given;

    for (const Layer& l : layers())
    {
        if (l.scope == "group")
        {
            groups.insert(l.name);
        }
    }

    for (const Json& g : order.array())
    {
        given.insert(g.asString());
    }

    if (given != groups || order.size() != groups.size())
    {
        return { 409, note("The groups have changed. Review them again.") };
    }

    updraft::db::Transaction tx(m_db);

    std::int64_t place = 0;
    for (const Json& g : order.array())
    {
        if (!m_db.execute("UPDATE settings_layers SET place = ? WHERE scope = 'group' AND name = ?",
                          { ++place, g.asString() }))
        {
            return { 500, note(m_db.lastError()) };
        }
    }

    if (!tx.commit())
    {
        return { 500, note(m_db.lastError()) };
    }

    m_audit.changed("machine-settings-changed", "group", Json().set("order", order), now);
    return { 200, Json().set("ok", true) };
}

std::string SettingsDesk::placeProblem(const std::string& scope, const std::string& name,
                                       const updraft::fleet::MachineCategories& categories)
{
    if (scope == "category")
    {
        return categories.value(name) ? "" : "There is no such category.";
    }

    const bool named = scope == "group"     ? FleetFields::name(name, 40)
                       : scope == "machine" ? FleetFields::machineId(name)
                                            : scope == "fleet" && name.empty();
    return named ? ""
                 : "expected {\"scope\": \"fleet\", \"category\", \"group\" or \"machine\", \"name\", \"set\": {...}}";
}

SettingsDesk::Answer SettingsDesk::change(const Json& body, const std::string& who, TimePoint now)
{
    if (body["order"].isArray())
    {
        return reorder(body["order"], now);
    }

    const std::string &scope = body["scope"].asString(), &name = body["name"].asString();

    if (const std::string bad = placeProblem(scope, name, MachineSorting::categories(m_db)); !bad.empty())
    {
        return { 400, note(bad) };
    }

    if (!body["set"].isObject() || body["set"].size() == 0)
    {
        return { 400, note("there is nothing to set") };
    }

    const auto all = layers();
    const auto at = std::find_if(all.begin(), all.end(),
                                 [&](const Layer& l)
                                 {
                                     return l.scope == scope && l.name == name;
                                 });

    if (at == all.end() && all.size() >= kMostLayers)
    {
        return { 409, note("There are too many groups and machines with settings of their own.") };
    }

    Json settings = at == all.end() ? Json(Json::Object{}) : at->settings;
    std::vector<std::string> paths;

    for (const auto& [path, value] : body["set"].object())
    {
        const auto* e = SettingsSchema::find(path);

        if (!e)
        {
            return
            {
                400, note("'" + updraft::fleet::AuditEntry::clean(path, 80) +
                          "' can't be set for a machine from here")
            };
        }

        if (e->part == Part::Software)
        {
            return { 400, note("Software for machines is set by assignments.") };
        }

        // A group that changes who is in which group would never come to rest.
        if (path == "categories")
        {
            return { 400, note("Categories are not a setting. Set them with the machine's tags.") };
        }

        if ((scope == "group" || scope == "category") && path == "host_groups")
        {
            return { 400, note("Set a machine's groups on the machine itself, or for all machines.") };
        }

        if (const std::string bad = value.isNull() ? std::string() : SettingsSchema::valueProblem(*e, value);
            !bad.empty())
        {
            return { 400, note(bad) };
        }

        SettingsSchema::set(&settings, path, value);
        paths.push_back(path);
    }

    updraft::db::Transaction tx(m_db);

    const std::int64_t place = at == all.end() ? std::int64_t(all.size()) + 1 : at->place;
    const bool ok =
        settings.size() == 0
            ? m_db.execute("DELETE FROM settings_layers WHERE scope = ? AND name = ?", { scope, name })
            : m_db.execute(
                  "INSERT INTO settings_layers(scope, name, place, settings, who, changed) VALUES (?,?,?,?,?,?) "
                  "ON CONFLICT(scope, name) DO UPDATE SET settings = excluded.settings, who = excluded.who, changed = excluded.changed",
                  { scope, name, place, settings.dump(), who, Time::toIso(now) });
    if (!ok)
    {
        return { 500, note(m_db.lastError()) };
    }

    const bool lists = std::any_of(paths.begin(), paths.end(),
                                   [](const std::string& p)
                                   {
                                       return SettingsSchema::find(p)->byName;
                                   });
    if (const std::string bad = lists ? togetherProblem() : std::string(); !bad.empty())
    {
        return { 409, note(bad) }; // the transaction takes it back
    }

    if (!tx.commit())
    {
        return { 500, note(m_db.lastError()) };
    }

    m_audit.changed("machine-settings-changed", scope, Json().set("name", name).set("settings", words(paths)), now);

    return
    {
        200,
        Json().set("settings", settings).set("waiting", std::int64_t(waiting(now).body["files"].size())).set("ok", true)
    };
}

// Each layer is good by itself. Together they may not be: a machine would refuse the whole file.
std::string SettingsDesk::togetherProblem() const
{
    const Plan all = plan();
    for (const Known& k : machines())
    {
        for (const Part part : { Part::Everyday, Part::Protected })
        {
            if (const std::string bad = SettingsSchema::problem(all.wanted(k.machine, k.groups, part), part);
                !bad.empty())
            {
                return "Together with what else is set for machine " + k.machine.substr(0, 8) + ": " + bad;
            }
        }
    }

    return {};
}

// ---- one machine ----------------------------------------------------------------------------------------------------------------

std::optional<SettingsDesk::File> SettingsDesk::file(const std::string& machine, Part part) const
{
    const auto r = m_db.queryRow("SELECT serial, file, signature FROM settings_files WHERE machine = ? AND part = ?",
                                 { machine, column(part) });

    if (!r)
    {
        return std::nullopt;
    }

    File f
    {
        r->integer(0),
        r->text(1),
        r->text(2)
    };

    if (const auto parsed = SettingsFile::parse(f.text, nullptr))
    {
        f.settings = parsed->settings;
    }

    return f;
}

bool SettingsDesk::save(const std::string& machine, Part part, const File& f) const
{
    return m_db.execute(
        "INSERT INTO settings_files(machine, part, serial, file, signature) VALUES (?,?,?,?,?) "
        "ON CONFLICT(machine, part) DO UPDATE SET serial = excluded.serial, file = excluded.file, signature = excluded.signature",
        { machine, column(part), f.serial, f.text, f.signature });
}

bool SettingsDesk::counts(const std::string& machine, Part part, const File& f, TimePoint now) const
{
    return m_trust.now()
        .verify(updraft::DocumentKind::Settings, SettingsFile::rightFor(part), f.text, f.signature, machine, now)
        .empty();
}

SettingsDesk::Due SettingsDesk::due(const std::string& machine, Part part, const Json& wanted,
                                    const std::optional<File>& held, const Json& seen, TimePoint now) const
{
    if (!held && wanted.size() == 0)
    {
        return Due::Nothing; // the fleet has nothing to say to it
    }

    if (!held || held->settings.dump() != wanted.dump())
    {
        return Due::Sign;
    }

    const std::int64_t there = seen[column(part)].asInt();

    const Json& refused = seen["refused"][column(part)];
    if (there == held->serial || (refused["final"].asBool() && refused["serial"].asInt() >= held->serial))
    {
        return Due::Nothing;
    }

    return there > held->serial || !counts(machine, part, *held, now)
               ? Due::Sign
               : Due::Send; // further than this database: that was set back
}

// Serials follow the clock, so a database that was set back does not hand out numbers its machines have seen.
SettingsFile SettingsDesk::fresh(const std::string& machine, Part part, const Json& settings,
                                 const std::optional<File>& held, TimePoint now)
{
    const std::int64_t seconds = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
    return { part, std::max(seconds, held ? held->serial + 1 : 1), machine, now, settings };
}

Json SettingsDesk::forMachine(const std::string& machine, const std::vector<std::string>& groups, const Json& seen,
                              TimePoint now)
{
    m_db.execute(
        "INSERT INTO settings_seen(machine, host_groups, seen) VALUES (?,?,?) ON CONFLICT(machine) DO UPDATE SET host_groups = excluded.host_groups, seen = excluded.seen",
        { machine, words(groups).dump(), seen.dump() });
    const Plan all = plan(machine);
    Json out = Json::Array{};

    for (const Part part : kParts)
    {
        const Json want = all.wanted(machine, groups, part);
        auto held = file(machine, part);
        const Due d = due(machine, part, want, held, seen, now);

        if (d == Due::Nothing)
        {
            continue;
        }

        if (d == Due::Sign)
        {
            const SettingsFile f = fresh(machine, part, want, held, now);
            const auto signature = m_approver.approveSettings(f, now);

            if (!signature)
            {
                continue; // it waits for a person
            }

            held = File
            {
                f.serial,
                f.dump(),
                *signature,
                want
            };

            if (!save(machine, part, *held))
            {
                continue;
            }
        }

        out.push(Json().set("file", held->text).set("signature", held->signature));
    }

    return out.size() > 0 ? out : Json();
}

std::string SettingsDesk::waitsFor(const std::string& machine, const std::vector<std::string>& groups, const Json& seen,
                                   TimePoint now) const
{
    const Plan all = plan(machine);
    std::string news;

    for (const Part part : kParts)
    {
        const Json want = all.wanted(machine, groups, part);
        const Due d = due(machine, part, want, file(machine, part), seen, now);
        if (d == Due::Send || (d == Due::Sign && m_approver.settingsProblem(part, machine, now).empty()))
        {
            news += column(part) + want.dump();
        }
    }

    return news.empty() ? news : Crypto::sha256Hex(news).substr(0, 16);
}

std::vector<SettingsDesk::Known> SettingsDesk::machines() const
{
    std::vector<Known> all;

    for (const auto& r : m_db.query("SELECT machine, host_groups, seen FROM settings_seen ORDER BY machine")
                             .value_or(updraft::db::Rows{}))
    {
        Known k
        {
            r.text(0),
            {},
            Json::parse(r.text(2)).value_or(Json())
        };

        const Json groups = Json::parse(r.text(1)).value_or(Json());
        for (const Json& g : groups.array())
        {
            k.groups.push_back(g.asString());
        }

        all.push_back(std::move(k));
    }

    return all;
}

std::optional<SettingsDesk::Known> SettingsDesk::known(const std::string& machine) const
{
    for (Known& k : machines())
    {
        if (k.machine == machine)
        {
            return std::move(k);
        }
    }

    return std::nullopt;
}

SettingsDesk::Answer SettingsDesk::machine(const std::string& id) const
{
    if (!FleetFields::machineId(id))
    {
        return { 404, note("there is no such machine") };
    }

    const auto k = known(id).value_or(Known
    {
        id,
        {},
        Json()
    });
    const Plan all = plan(id);
    Json settings = Json::Object{}, files = Json::Object{};

    if (const auto values = all.categoriesOf(id); !values.empty())
    {
        settings.set("categories", Json().set("value", words(values)).set("from", "machine"));
    }

    for (const Layer* l : all.of(id, k.groups))
    {
        for (const auto* e : SettingsSchema::in(l->settings))
        {
            settings.set(
                e->path,
                Json()
                    .set("value", SettingsSchema::at(l->settings, e->path))
                    .set("from", l->scope == "group" || l->scope == "category" ? l->scope + " " + l->name : l->scope));
        }
    }

    for (const Part part : kParts)
    {
        if (const auto f = file(id, part))
        {
            files.set(column(part), Json()
                                        .set("serial", f->serial)
                                        .set("current", f->settings.dump() == all.wanted(id, k.groups, part).dump()));
        }
    }

    return
    {
        200, Json()
                 .set("settings", std::move(settings))
                 .set("groups", words(k.groups))
                 .set("files", std::move(files))
                 .set("seen", k.seen)
                 .set("system", systemOf(id))
                 .set("ok", true)
    };
}

Json SettingsDesk::systemOf(const std::string& machine) const
{
    const auto all = SystemStore(m_db).all(machine);
    return all.empty() ? Json() : updraft::SystemReport::toJson(all.begin()->second.states);
}

SettingsDesk::Answer SettingsDesk::states() const
{
    Json machines = Json::Object{};

    for (const auto& [id, report] : SystemStore(m_db).all())
    {
        machines.set(id, updraft::SystemReport::toJson(report.states));
    }

    return { 200, Json().set("machines", std::move(machines)).set("ok", true) };
}

// ---- what a person has to sign --------------------------------------------------------------------------------------------------

SettingsDesk::Answer SettingsDesk::waiting(TimePoint now) const
{
    const Plan all = plan();
    Json out = Json::Array{};

    for (const Known& k : machines())
    {
        for (const Part part : kParts)
        {
            const Json want = all.wanted(k.machine, k.groups, part);
            const auto held = file(k.machine, part);

            if (out.size() >= kMostApproved || due(k.machine, part, want, held, k.seen, now) != Due::Sign ||
                m_approver.settingsProblem(part, k.machine, now).empty())
            {
                continue;
            }

            out.push(Json()
                         .set("file", fresh(k.machine, part, want, held, now).dump())
                         .set("before", held ? held->settings : Json(Json::Object{})));
        }
    }

    return { 200, Json().set("files", std::move(out)).set("ok", true) };
}

SettingsDesk::Answer SettingsDesk::takeApproved(const Json& body, const std::string& who, TimePoint now)
{
    const Json& files = body["files"];

    if (!files.isArray() || files.size() == 0 || files.size() > kMostApproved)
    {
        return { 400, note("expected {\"files\": [{\"file\", \"signature\"}]}") };
    }

    const Plan all = plan();
    std::vector<std::pair<SettingsFile, File>> good;

    for (const Json& one : files.array())
    {
        std::string why;
        const std::string &text = one["file"].asString(), &signature = one["signature"].asString();
        const auto f = SettingsFile::parse(text, &why);

        if (!f)
        {
            return { 400, note(why) };
        }

        const auto k = known(f->machine);
        const auto held = file(f->machine, f->part);
        // Only what somebody asked for here: a signature for anything else is of no use to this server.
        if (!k || f->settings.dump() != all.wanted(f->machine, k->groups, f->part).dump() ||
            (held && f->serial <= held->serial) ||
            f->serial > fresh(f->machine, f->part, {}, held, now + std::chrono::hours(1)).serial)
        {
            return { 409, note("The settings have changed. Review them again.") };
        }

        File file
        {
            f->serial,
            text,
            signature,
            f->settings
        };

        if (why = m_trust.now().verify(updraft::DocumentKind::Settings, SettingsFile::rightFor(f->part), text,
                                       signature, f->machine, now);
            !why.empty())
        {
            m_audit.approvalRefused(why, now);
            return { 403, note("No machine would take that: " + why) };
        }

        good.emplace_back(*f, std::move(file));
    }

    updraft::db::Transaction tx(m_db);

    for (const auto& [f, stored] : good)
    {
        if (!save(f.machine, f.part, stored))
        {
            return { 500, note(m_db.lastError()) };
        }
    }

    if (!tx.commit())
    {
        return { 500, note(m_db.lastError()) };
    }

    m_audit.changed("machine-settings-signed", who, Json().set("machines", std::int64_t(good.size())), now);
    return { 200, Json().set("taken", std::int64_t(good.size())).set("ok", true) };
}
