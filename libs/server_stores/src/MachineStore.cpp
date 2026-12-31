#include "MachineStore.h"

#include "AbilityStore.h"
#include "AccountStore.h"
#include "ComplianceHistory.h"
#include "DiskStore.h"
#include "SoftwareStore.h"
#include "SystemStore.h"
#include "WakeStore.h"

#include "updraft/fleet/Presence.h"
#include "updraft/fleet/PresenceClassifier.h"
#include "updraft/rule_lang/RuleEngine.h"

#include <algorithm>
#include <set>

using namespace updraft::fleet;
using updraft::base::Time;
using updraft::base::TimePoint;
using Json = MachineStore::Json;

bool MachineStore::createTables(std::string* err) const
{
    const bool ok =
        m_db.execute(R"(CREATE TABLE IF NOT EXISTS machine_telemetry (
            machine TEXT PRIMARY KEY, received TEXT NOT NULL, platform TEXT, agent TEXT, host_groups TEXT, label TEXT,
            hostname TEXT, interval_min INTEGER, facts TEXT NOT NULL))") &&
        m_db.execute(
            "CREATE TABLE IF NOT EXISTS machine_names (machine TEXT PRIMARY KEY, label TEXT NOT NULL, hostname TEXT NOT NULL)") &&
        m_db.execute(
            "CREATE TABLE IF NOT EXISTS machine_details (machine TEXT PRIMARY KEY, details TEXT NOT NULL, seen_from TEXT NOT NULL, seen_at TEXT NOT NULL)") &&
        m_db.execute(
            "CREATE TABLE IF NOT EXISTS machine_trust (machine TEXT PRIMARY KEY, received TEXT NOT NULL, keys TEXT NOT NULL)") &&
        m_db.execute(R"(CREATE TABLE IF NOT EXISTS telemetry_history (
            id $ID, machine TEXT NOT NULL, metric TEXT NOT NULL, ts TEXT NOT NULL, value $REAL NOT NULL))") &&
        m_db.execute("CREATE INDEX IF NOT EXISTS idx_history ON telemetry_history(machine, metric, id)") &&
        m_db.execute(
            "CREATE TABLE IF NOT EXISTS rules (id TEXT PRIMARY KEY, position INTEGER NOT NULL, json TEXT NOT NULL)") &&
        MachineAbout(m_db).createTables() && WakeStore(m_db).createTables() && DiskStore(m_db).createTables() &&
        SystemStore(m_db).createTables() && AbilityStore(m_db).createTables() && AccountStore(m_db).createTables() &&
        SoftwareStore(m_db).createTables() && ExceptionStore(m_db).createTables() &&
        ComplianceHistory(m_db).createTables();

    if (!ok && err)
    {
        *err = m_db.lastError();
    }

    return ok;
}

std::set<std::string> MachineStore::known() const
{
    std::set<std::string> out;

    const auto rows = m_db.query(
        // what makes a row in m_rows.loadRows()
        "SELECT machine FROM machine_telemetry UNION SELECT machine FROM machine_state");
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        out.insert(q.text(0));
    }

    return out;
}

std::vector<MachineStore::Contact> MachineStore::contacts() const
{
    std::map<std::string, Contact> all;

    const auto each = [this](const char* sql, const auto& f)
    {
        const auto rows = m_db.query(sql);
        for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
        {
            f(q);
        }
    };

    const auto named = [](Contact& c, const std::string& label, const std::string& hostname)
    {
        if (const std::string& text = label.empty() ? hostname : label; !text.empty())
        {
            c.name = text;
        }
    };

    const auto from = [&](const updraft::db::Row& q)
    {
        Contact& contact = all[q.text(0)];
        contact.lastSeen = q.text(1);
        contact.intervalMinutes = int(q.integer(2));

        named(contact, q.text(3), q.text(4));
    };

    each("SELECT machine, received, interval_min, label, hostname FROM machine_telemetry", from);

    const auto readContact = [&](const updraft::db::Row& q)
    {
        Contact& contact = all[q.text(0)];
        contact.lastSeen = std::max(contact.lastSeen, q.text(1));
    };

    each("SELECT machine, MAX(received) FROM machine_state GROUP BY machine", readContact);

    const auto readName = [&](const updraft::db::Row& q)
    {
        if (const auto it = all.find(q.text(0)); it != all.end())
        {
            named(it->second, q.text(1), q.text(2));
        }
    };

    each("SELECT machine, label, hostname FROM machine_names", readName);

    for (const auto& [id, about] : MachineAbout(m_db).all({}))
    {
        if (const auto it = all.find(id); it != all.end())
        {
            it->second.tags = { about.tags.begin(), about.tags.end() };
        }
    }

    std::vector<Contact> out;

    for (auto& [id, c] : all)
    {
        c.id = id;

        if (c.name.empty())
        {
            c.name = id.substr(0, 12);
        }

        out.push_back(std::move(c));
    }

    return out;
}

void MachineStore::applyExceptions(const std::string& machine, const ExceptionStore::Map& exceptions,
                                   std::vector<Finding>* findings)
{
    for (Finding& finding : *findings)
    {
        if (const auto exception = exceptions.find({ finding.ruleId, machine }); exception != exceptions.end())
        {
            exception->second.apply(&finding);
        }
    }
}

std::map<std::string, std::vector<Finding>> MachineStore::findings(const std::string& only, TimePoint now) const
{
    const auto rules = m_rules.all();
    const auto exceptions = ExceptionStore(m_db).inForce(now);
    std::map<std::string, std::vector<Finding>> out;

    for (const MachineRows::Row& row : m_rows.loadRows(only))
    {
        auto found = RuleEngine::evaluateAll(rules, MachineRows::objectOf(row.facts), row.groups);

        applyExceptions(row.id, exceptions, &found);
        out[row.id] = std::move(found);
    }

    return out;
}

void MachineStore::addAdvice(const MachineRows::Row& row, const std::vector<ComplianceRule>& rules,
                             updraft::FleetAdvice* out)
{
    for (const ComplianceRule& rule : rules)
    {
        if (out->items.size() < updraft::FleetAdvice::kMost &&
            RuleEngine::evaluate(rule, MachineRows::objectOf(row.facts), row.groups).verdict == Verdict::Fail)
        {
            out->items.push_back({ updraft::FleetAdvice::line(rule.title), *rule.notice });
        }
    }
}

updraft::FleetAdvice MachineStore::advice(const std::string& machine, TimePoint now) const
{
    updraft::FleetAdvice out;
    auto rules = m_rules.all();

    const auto isSilent = [](const ComplianceRule& rule)
    {
        return !rule.notice;
    };

    std::erase_if(rules, isSilent);

    if (rules.empty())
    {
        return out; // nothing is asked of the database for each report of a fleet that shows none
    }

    const auto exceptions = ExceptionStore(m_db).inForce(now);

    const auto isExcepted = [&](const ComplianceRule& rule)
    {
        return exceptions.contains({ rule.id, machine });
    };

    std::erase_if(rules, isExcepted);

    for (const MachineRows::Row& row : m_rows.loadRows(machine))
    {
        addAdvice(row, rules, &out);
    }

    return out;
}

Json MachineStore::findingsJson(const std::string& machine, std::vector<Finding> findings,
                                const ExceptionStore::Map& exceptions, Json* counts)
{
    int pass = 0;
    int fail = 0;
    int unknown = 0;
    int excepted = 0;

    Json fa
    {
        Json::Array{}
    };

    for (Finding& f : findings)
    {
        const auto found = exceptions.find({ f.ruleId, machine });

        if (found != exceptions.end())
        {
            found->second.apply(&f);
        }

        pass += f.verdict == Verdict::Pass;
        fail += f.verdict == Verdict::Fail;
        unknown += f.verdict == Verdict::Unknown;
        excepted += f.verdict == Verdict::Excepted;

        if (f.verdict == Verdict::NotApplicable)
        {
            continue;
        }

        Json json;

        if (f.verdict == Verdict::Excepted)
        {
            json.set("reason", found->second.reason).set("until", found->second.until);
        }

        json.set("evidence", f.evidence).set("rule", f.ruleId).set("verdict", RuleEngine::verdictLabel(f.verdict));
        fa.push(std::move(json));
    }

    counts->set("excepted", excepted)
        .set("fail", fail)
        .set("pass", pass)
        .set("rate", RuleEngine::passRate(findings))
        .set("unknown", unknown);
    return fa;
}

Json MachineStore::toJson(const MachineRows::Row& r, TimePoint now, const std::vector<ComplianceRule>& rules,
                          const ExceptionStore::Map& exceptions, bool detail)
{
    const Presence presence = PresenceClassifier::classify(Time::parseIso(r.lastSeen), now, r.intervalMinutes);
    Json counts;
    const Json findings = findingsJson(r.id, RuleEngine::evaluateAll(rules, MachineRows::objectOf(r.facts), r.groups),
                                       exceptions, &counts);
    Json json;

    json.set("agent", r.agent).set("compliance", counts);

    if (detail)
    {
        json.set("facts", MachineRows::objectOf(r.facts)).set("findings", findings);
    }

    if (detail && !r.disks.isNull())
    {
        json.set("disks", r.disks);
    }

    if (detail && !r.system.isNull())
    {
        json.set("system", r.system);
    }

    if (detail && !r.accounts.isNull())
    {
        json.set("accounts", r.accounts);
    }

    if (detail && !r.adminTerms.isNull())
    {
        json.set("admin_terms", r.adminTerms);
    }

    json.set("host_groups", Json::Array(r.groups.begin(), r.groups.end()));

    if (!r.hostname.empty())
    {
        json.set("hostname", r.hostname);
    }

    json.set("id", r.id).set("interval_minutes", r.intervalMinutes);

    if (!r.computer.isNull())
    {
        json.set("computer", r.computer);
    }

    if (!r.trust.isNull())
    {
        json.set("trust", r.trust);
    }

    if (!r.software.isNull())
    {
        json.set("software", r.software);
    }

    if (!r.label.empty())
    {
        json.set("label", r.label);
    }

    if (!r.lacks.isNull())
    {
        json.set("lacks", r.lacks);
    }

    json.set("last_seen", r.lastSeen)
        .set("platform", r.platform)
        .set("presence", PresenceClassifier::label(presence))
        .set("products", r.products);

    if (!r.about.empty())
    {
        json.set("tags", Json::Array(r.about.tags.begin(), r.about.tags.end()))
            .set("note", r.about.note)
            .set("about_by", r.about.by)
            .set("about_at", r.about.at);
    }

    return json;
}

Json MachineStore::machines(TimePoint now, bool facts) const
{
    const auto rules = m_rules.all();
    const auto exceptions = ExceptionStore(m_db).inForce(now);

    Json out
    {
        Json::Array{}
    };

    for (const MachineRows::Row& r : m_rows.loadRows())
    {
        Json one = toJson(r, now, rules, exceptions, false);

        if (facts)
        {
            one.set("facts", MachineRows::objectOf(r.facts));
        }

        if (facts && !r.accounts.isNull())
        {
            one.set("accounts", r.accounts);
        }

        out.push(std::move(one));
    }

    Json result;

    result.set("machines", std::move(out));
    return result;
}

Json MachineStore::matching(const Json& expr, TimePoint now) const
{
    const auto rules = m_rules.all();
    const auto exceptions = ExceptionStore(m_db).inForce(now);

    Json out
    {
        Json::Array{}
    };

    std::int64_t undetermined = 0;

    for (const MachineRows::Row& r : m_rows.loadRows())
    {
        const Finding finding = RuleEngine::evaluateExpr(expr, MachineRows::objectOf(r.facts));

        undetermined += finding.verdict == Verdict::Unknown;

        if (finding.verdict == Verdict::Pass)
        {
            out.push(toJson(r, now, rules, exceptions, false).set("evidence", finding.evidence));
        }
    }

    return Json().set("machines", std::move(out)).set("undetermined", undetermined);
}

Json MachineStore::machine(const std::string& id, TimePoint now) const
{
    const auto rules = m_rules.all();

    if (id.empty())
    {
        return {};
    }

    for (const MachineRows::Row& r : m_rows.loadRows(id))
    {
        return toJson(r, now, rules, ExceptionStore(m_db).inForce(now), true);
    }

    return {};
}

std::vector<std::string> MachineStore::products(const std::string& id) const
{
    std::vector<std::string> all;

    for (const updraft::db::Row& r :
         m_db.query("SELECT product FROM machine_state WHERE machine = ? AND product <> ''", { id })
             .value_or(updraft::db::Rows{}))
    {
        all.push_back(r.text(0));
    }

    return all;
}

Json MachineStore::history(const std::string& id, const std::string& metric) const
{
    Json points
    {
        Json::Array{}
    };

    if (const auto rows = m_db.query(
            "SELECT ts, value FROM telemetry_history WHERE machine = ? AND metric = ? ORDER BY id", { id, metric }))
    {
        for (const updraft::db::Row& q : *rows)
        {
            Json json;

            points.push(std::move(json.set("ts", q.text(0)).set("value", q.real(1))));
        }
    }

    Json result;

    result.set("metric", metric).set("points", std::move(points));
    return result;
}

Json MachineStore::complianceWith(const ComplianceRule& rule, const std::vector<MachineRows::Row>& rows,
                                  const std::vector<Json>& facts, const ExceptionStore::Map& exceptions)
{
    int pass = 0;
    int fail = 0;
    int unknown = 0;
    Json failing = Json::Array{};
    Json allowed = Json::Array{};

    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const MachineRows::Row& row = rows[i];
        const Finding finding = RuleEngine::evaluate(rule, facts[i], row.groups);

        pass += finding.verdict == Verdict::Pass;
        unknown += finding.verdict == Verdict::Unknown;

        if (finding.verdict != Verdict::Fail)
        {
            continue;
        }

        Json json = Json().set("evidence", finding.evidence).set("label", row.label).set("machine", row.id);
        const auto exception = exceptions.find({ rule.id, row.id });

        if (exception == exceptions.end())
        {
            ++fail;
            failing.push(std::move(json));
            continue;
        }

        allowed.push(std::move(json.set("by", exception->second.by)
                                   .set("reason", exception->second.reason)
                                   .set("until", exception->second.until)));
    }

    Json json;

    json.set("excepted", std::int64_t(allowed.size()))
        .set("excepted_machines", std::move(allowed))
        .set("fail", fail)
        .set("failing", std::move(failing))
        .set("id", rule.id)
        .set("pass", pass)
        .set("title", rule.title)
        .set("unknown", unknown);
    return json;
}

Json MachineStore::compliance(TimePoint now) const
{
    const auto exceptions = ExceptionStore(m_db).inForce(now);
    const auto rules = m_rules.all();
    const auto rows = m_rows.loadRows();
    std::vector<Json> facts;

    for (const MachineRows::Row& row : rows)
    {
        facts.push_back(MachineRows::objectOf(row.facts));
    }

    Json out = Json::Array{};

    for (const ComplianceRule& rule : rules)
    {
        out.push(complianceWith(rule, rows, facts, exceptions));
    }

    Json result;

    result.set("machines", std::int64_t(rows.size())).set("rules", std::move(out));
    return result;
}
