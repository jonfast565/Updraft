#include "MachineStore.h"

#include "AbilityStore.h"
#include "AccountStore.h"
#include "AdminTermStore.h"
#include "ComplianceHistory.h"
#include "DiskStore.h"
#include "FleetFields.h"
#include "SoftwareStore.h"
#include "SystemStore.h"
#include "WakeStore.h"

#include "updraft/base/Text.h"
#include "updraft/db/Transaction.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Approver.h"
#include "updraft/fleet/Presence.h"
#include "updraft/fleet/PresenceClassifier.h"
#include "updraft/fleet/Rights.h"
#include "updraft/model/ComputerDetails.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/rule_lang/MachineTags.h"
#include "updraft/rule_lang/RuleEngine.h"
#include "updraft/rule_lang/RuleParser.h"

#include <algorithm>
#include <set>

using namespace updraft::fleet;
using updraft::base::Text;
using updraft::base::Time;
using updraft::base::TimePoint;
using Json = MachineStore::Json;

// Facts are scalars only (a string up to 120 characters, a number or a bool), so one agent cannot bloat the store.
bool MachineStore::validFacts(const Json& facts, Facts* clean)
{
    if (!facts.isObject())
    {
        return true; // as the Qt server read it: anything else is no facts
    }

    if (facts.size() > std::size_t(kMaxFacts))
    {
        return false;
    }

    for (const auto& [key, v] : facts.object())
    {
        if (!FleetFields::name(Text::replaceAll(key, "+", "_"), 80))
        {
            return false; // a package's name may have a plus: libstdc++6
        }

        if (!(v.isBool() || v.isNumber() || (v.isString() && FleetFields::plainText(v.asString(), 120))))
        {
            return false;
        }

        if (MachineTags::isFact(key))
        {
            continue; // tags are the operators' word: a machine cannot give itself one
        }

        (*clean)[key] = v;
    }

    return true;
}

bool MachineStore::validGroups(const Json& groups, std::vector<std::string>* out)
{
    if (!groups.isArray())
    {
        return true;
    }

    if (groups.size() > 20)
    {
        return false;
    }

    for (const Json& g : groups.array())
    {
        if (!FleetFields::name(g.asString(), 40))
        {
            return false;
        }

        out->push_back(g.asString());
    }

    return true;
}

Json MachineStore::objectOf(const Facts& facts)
{
    Json json
    {
        Json::Object{}
    };

    for (const auto& [k, v] : facts)
    {
        json.set(k, v);
    }

    return json;
}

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

bool MachineStore::storeTelemetry(const Json& o, const std::string& now) const
{
    const std::string& machine = o["machine"].asString();
    const std::string& label = o["label"].asString();
    const std::string& hostname = o["hostname"].asString();
    Facts facts;
    std::vector<std::string> groups;

    if (!FleetFields::machineId(machine) || !validFacts(o["facts"], &facts) || !validGroups(o["host_groups"], &groups))
    {
        return false;
    }

    if (!FleetFields::plainText(label, 60) || !FleetFields::plainText(hostname, 100))
    {
        return false;
    }

    const auto interval = o["check_interval_minutes"].integer().value_or(kDefaultIntervalMinutes);

    if (interval < 1 || interval > 60 * 24 * 7)
    {
        return false;
    }

    if (!m_db.execute(
            "INSERT INTO machine_telemetry(machine, received, platform, agent, host_groups, label, hostname, interval_min, facts) VALUES (?,?,?,?,?,?,?,?,?) "
            "ON CONFLICT(machine) DO UPDATE SET received = excluded.received, platform = excluded.platform, agent = excluded.agent, host_groups = excluded.host_groups, "
            "label = excluded.label, hostname = excluded.hostname, interval_min = excluded.interval_min, facts = excluded.facts",
            {
                machine, now, FleetFields::left(o["platform"].asString(), 40),
                FleetFields::left(o["agent"].asString(), 40), Text::join(groups, ","), label, hostname,
                std::int64_t(interval), objectOf(facts).dump()
            }))
    {
        return false;
    }

    storeHistory(machine, facts, now);
    return true;
}

bool MachineStore::validName(const Json& report)
{
    return FleetFields::plainText(report["label"].asString(), 60) &&
           FleetFields::plainText(report["hostname"].asString(), 100);
}

// What it is called comes with what is installed. A machine that says no name any more has none.
bool MachineStore::storeName(const Json& report) const
{
    const std::string& machine = report["machine"].asString();
    const std::string& label = report["label"].asString();
    const std::string& hostname = report["hostname"].asString();

    if (label.empty() && hostname.empty())
    {
        return m_db.execute("DELETE FROM machine_names WHERE machine = ?", { machine });
    }

    return m_db.execute(
        "INSERT INTO machine_names(machine, label, hostname) VALUES (?,?,?) ON CONFLICT(machine) DO UPDATE SET label = excluded.label, hostname = excluded.hostname",
        { machine, label, hostname });
}

bool MachineStore::validDetails(const Json& report)
{
    return report["computer"].isNull() || updraft::ComputerDetails::read(report["computer"]);
}

bool MachineStore::storeDetails(const Json& report, const std::string& now) const
{
    const std::string& machine = report["machine"].asString();

    if (report["computer"].isNull())
    {
        return m_db.execute("DELETE FROM machine_details WHERE machine = ?", { machine });
    }

    return m_db.execute(
        "INSERT INTO machine_details(machine, details, seen_from, seen_at) VALUES (?,?,'',?) ON CONFLICT(machine) DO UPDATE SET details = excluded.details",
        { machine, report["computer"].dump(), now });
}

void MachineStore::seenFrom(const std::string& machine, const std::string& address, const std::string& now) const
{
    m_db.execute("UPDATE machine_details SET seen_from = ?, seen_at = ? WHERE machine = ?", { address, now, machine });
}

// Its texts are facts too, so that rules and smart groups can ask for them.
void MachineStore::addComputerFacts(const Json& details, Facts* facts)
{
    for (const auto& [key, value] : details.object())
    {
        if (value.isString())
        {
            (*facts)["computer." + key] = value;
        }
    }
}

void MachineStore::addDetails(std::map<std::string, Row>& rows, const std::string& only) const
{
    const auto all = rowsOf("SELECT machine, details, seen_from, seen_at FROM machine_details", only);
    for (const updraft::db::Row& stored : all ? *all : updraft::db::Rows{})
    {
        const auto row = rows.find(stored.text(0));
        const auto details = Json::parse(stored.text(1));

        if (row == rows.end() || !details || !details->isObject())
        {
            continue;
        }

        addComputerFacts(*details, &row->second.facts);
        row->second.computer = *details;

        if (!stored.text(2).empty())
        {
            row->second.computer.set("seen_from", stored.text(2)).set("seen_at", stored.text(3));
        }
    }
}

void MachineStore::addNames(std::map<std::string, Row>& rows, const std::string& only) const
{
    const auto names = rowsOf("SELECT machine, label, hostname FROM machine_names", only);
    for (const updraft::db::Row& q : names ? *names : updraft::db::Rows{})
    {
        const auto row = rows.find(q.text(0));

        if (row == rows.end())
        {
            continue;
        }

        row->second.label = q.text(1);
        row->second.hostname = q.text(2);
    }
}

bool MachineStore::storeTrust(const Json& o, const std::string& now) const
{
    const std::string& machine = o["machine"].asString();
    const std::string& problem = o["problem"].asString();
    const auto serial = o["serial"].integer();

    if (!FleetFields::machineId(machine) || !serial || *serial < 0 ||
        !updraft::KeyFingerprint::valid(o["root"].asString()))
    {
        return false;
    }

    if (!problem.empty() && problem != "refused" && problem != "damaged")
    {
        return false;
    }

    Json json = Json().set("root", o["root"]).set("serial", *serial).set("received", now);

    if (!problem.empty())
    {
        json.set("problem", problem);
    }

    if (const auto policy = o["policy"].integer(); policy && *policy >= 0)
    {
        json.set("policy", *policy);
    }

    return m_db.execute(
        "INSERT INTO machine_trust(machine, received, keys) VALUES (?,?,?) ON CONFLICT(machine) DO UPDATE SET received = excluded.received, keys = excluded.keys",
        { machine, now, json.dump() });
}

void MachineStore::addTrust(std::map<std::string, Row>& rows, const std::string& only) const
{
    const auto trust = rowsOf("SELECT machine, keys FROM machine_trust", only);
    for (const updraft::db::Row& q : trust ? *trust : updraft::db::Rows{})
    {
        if (const auto row = rows.find(q.text(0)); row != rows.end())
        {
            row->second.trust = Json::parse(q.text(1)).value_or(Json());
        }
    }
}

// What rules can ask of them are facts; the lists themselves are for the machine's page.
void MachineStore::addDisks(std::map<std::string, Row>& rows, const std::string& only) const
{
    for (auto& [id, disks] : DiskStore(m_db).all(only))
    {
        const auto row = rows.find(id);

        if (row == rows.end())
        {
            continue;
        }

        for (const auto& [key, value] : disks.facts())
        {
            row->second.facts[key] = value;
        }

        row->second.disks = disks.toJson();
    }
}

void MachineStore::addAbilities(std::map<std::string, Row>& rows, const std::string& only) const
{
    for (const auto& [id, abilities] : AbilityStore(m_db).all(only))
    {
        if (const auto row = rows.find(id); row != rows.end())
        {
            row->second.lacks = abilities.toJson();
        }
    }
}

void MachineStore::addSystem(std::map<std::string, Row>& rows, const std::string& only) const
{
    for (const auto& [id, report] : SystemStore(m_db).all(only))
    {
        const auto row = rows.find(id);

        if (row == rows.end())
        {
            continue;
        }

        for (const auto& [key, value] : report.facts())
        {
            row->second.facts[key] = value;
        }

        row->second.system = updraft::SystemReport::toJson(report.states);
    }
}

void MachineStore::addAccounts(std::map<std::string, Row>& rows, const std::string& only) const
{
    for (auto& [id, accounts] : AccountStore(m_db).all(only))
    {
        const auto row = rows.find(id);

        if (row == rows.end())
        {
            continue;
        }

        for (const auto& [key, value] : accounts.facts())
        {
            row->second.facts[key] = value;
        }

        row->second.accounts = accounts.toJson();
    }

    for (const auto& [id, terms] : AdminTermStore(m_db).all(only))
    {
        const auto row = rows.find(id);

        if (row == rows.end())
        {
            continue;
        }

        row->second.adminTerms = Json(Json::Array{});

        for (const updraft::AdminTerm& t : terms)
        {
            row->second.adminTerms.push(t.toJson());
        }
    }
}

void MachineStore::addSoftware(std::map<std::string, Row>& rows, const std::string& only) const
{
    for (auto& [id, software] : SoftwareStore(m_db).all(only))
    {
        if (const auto row = rows.find(id); row != rows.end())
        {
            row->second.software = std::move(software);
        }
    }
}

// Tags become facts here, after everything a machine reported, so that conditions and rules can ask for them.
void MachineStore::addAbout(std::map<std::string, Row>& rows, const std::string& only) const
{
    for (auto& [id, about] : MachineAbout(m_db).all(only))
    {
        const auto row = rows.find(id);

        if (row == rows.end())
        {
            continue;
        }

        for (const std::string& t : about.tags)
        {
            row->second.facts[MachineTags::fact(t)] = true;
        }

        row->second.about = about;
    }
}

std::set<std::string> MachineStore::known() const
{
    std::set<std::string> out;

    const auto rows = m_db.query(
        // what makes a row in loadRows()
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
    const auto rules = loadRules();
    const auto exceptions = ExceptionStore(m_db).inForce(now);
    std::map<std::string, std::vector<Finding>> out;

    for (const Row& row : loadRows(only))
    {
        auto found = RuleEngine::evaluateAll(rules, objectOf(row.facts), row.groups);

        applyExceptions(row.id, exceptions, &found);
        out[row.id] = std::move(found);
    }

    return out;
}

void MachineStore::addAdvice(const Row& row, const std::vector<ComplianceRule>& rules, updraft::FleetAdvice* out)
{
    for (const ComplianceRule& rule : rules)
    {
        if (out->items.size() < updraft::FleetAdvice::kMost &&
            RuleEngine::evaluate(rule, objectOf(row.facts), row.groups).verdict == Verdict::Fail)
        {
            out->items.push_back({ updraft::FleetAdvice::line(rule.title), *rule.notice });
        }
    }
}

updraft::FleetAdvice MachineStore::advice(const std::string& machine, TimePoint now) const
{
    updraft::FleetAdvice out;
    auto rules = loadRules();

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

    for (const Row& row : loadRows(machine))
    {
        addAdvice(row, rules, &out);
    }

    return out;
}

void MachineStore::storeHistory(const std::string& machine, const Facts& facts, const std::string& now) const
{
    std::set<std::string> known;

    if (const auto rows = m_db.query("SELECT DISTINCT metric FROM telemetry_history WHERE machine = ?", { machine }))
    {
        for (const updraft::db::Row& q : *rows)
        {
            known.insert(q.text(0));
        }
    }

    for (const auto& [metric, v] : facts)
    {
        if (!v.isNumber() || (!known.contains(metric) && known.size() >= kMostMetrics))
        {
            continue;
        }

        known.insert(metric);
        m_db.execute("INSERT INTO telemetry_history(machine, metric, ts, value) VALUES (?,?,?,?)",
                     { machine, metric, now, v.asNumber() });
        m_db.execute("DELETE FROM telemetry_history WHERE machine = ? AND metric = ? AND id NOT IN "
                     "(SELECT id FROM telemetry_history WHERE machine = ? AND metric = ? ORDER BY id DESC LIMIT ?)",
                     { machine, metric, machine, metric, std::int64_t(kHistoryPerMetric) });
    }
}

void MachineStore::addTelemetry(std::map<std::string, Row>& rows, const std::string& only) const
{
    const auto all = rowsOf(
        "SELECT machine, received, platform, agent, host_groups, label, hostname, interval_min, facts FROM machine_telemetry",
        only);
    for (const updraft::db::Row& stored : all ? *all : updraft::db::Rows{})
    {
        Row& row = rows[stored.text(0)];
        row.id = stored.text(0);
        row.lastSeen = stored.text(1);
        row.platform = stored.text(2);
        row.agent = stored.text(3);

        if (!stored.text(4).empty())
        {
            row.groups = Text::split(stored.text(4), ',');
        }

        row.label = stored.text(5);
        row.hostname = stored.text(6);
        row.intervalMinutes = int(stored.integer(7));

        const auto facts = Json::parse(stored.text(8));

        if (!facts)
        {
            continue;
        }

        for (const auto& [name, value] : facts->object())
        {
            row.facts[name] = value;
        }
    }
}

void MachineStore::addSnapshots(std::map<std::string, Row>& rows, const std::string& only) const
{
    const auto st = rowsOf(
        "SELECT machine, received, platform, agent, host_groups, product, installed, channel, install_mode, ready, delivery FROM machine_state",
        only, " ORDER BY product");
    for (const updraft::db::Row& s : st ? *st : updraft::db::Rows{})
    {
        Row& row = rows[s.text(0)];
        row.id = s.text(0);

        if (s.text(1) > row.lastSeen)
        {
            row.lastSeen = s.text(1);
        }

        if (row.platform.empty())
        {
            row.platform = s.text(2);
        }

        if (row.agent.empty())
        {
            row.agent = s.text(3);
        }

        if (row.groups.empty() && !s.text(4).empty())
        {
            row.groups = Text::split(s.text(4), ',');
        }

        const std::string text = s.text(5);
        const std::string ready = s.text(9);
        const std::string delivery = s.text(10);

        if (text.empty())
        {
            continue; // it has none
        }

        Json po;

        po.set("channel", s.text(7));

        if (!delivery.empty())
        {
            po.set("delivery", delivery);
        }

        po.set("install_mode", s.text(8)).set("installed", s.text(6)).set("product", text);

        if (!ready.empty())
        {
            po.set("ready", ready);
        }

        row.products.push(std::move(po));
        row.facts["product." + text + ".installed"] = s.text(6);
        row.facts["product." + text + ".channel"] = s.text(7);

        if (!ready.empty())
        {
            row.facts["product." + text + ".ready"] = ready;
        }
    }
}

std::optional<updraft::db::Rows> MachineStore::rowsOf(const std::string& select, const std::string& only,
                                                      const char* order) const
{
    return only.empty() ? m_db.query(select + order) : m_db.query(select + " WHERE machine = ?" + order, { only });
}

std::vector<MachineStore::Row> MachineStore::loadRows(const std::string& only) const
{
    std::map<std::string, Row> rows;

    addTelemetry(rows, only);
    addSnapshots(rows, only);
    addNames(rows, only);
    addDetails(rows, only);
    addTrust(rows, only);
    addDisks(rows, only);
    addSystem(rows, only);
    addAbilities(rows, only);
    addAccounts(rows, only);
    addSoftware(rows, only);
    addAbout(rows, only);

    std::vector<Row> out;

    for (auto& [id, r] : rows)
    {
        if (!r.agent.empty())
        {
            r.facts["agent.version"] = r.agent;
        }

        if (!r.platform.empty())
        {
            r.facts["platform"] = r.platform;
        }

        out.push_back(std::move(r));
    }

    return out;
}

std::vector<ComplianceRule> MachineStore::loadRules() const
{
    std::vector<ComplianceRule> out;

    const auto rows = m_db.query("SELECT json FROM rules ORDER BY position");
    for (const updraft::db::Row& row : rows ? *rows : updraft::db::Rows{})
    {
        const auto parsed = Json::parse(row.text(0));
        const auto rule = parsed ? RuleParser::fromJson(*parsed) : std::nullopt;
        if (rule)
        {
            out.push_back(*rule);
        }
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

Json MachineStore::toJson(const Row& r, TimePoint now, const std::vector<ComplianceRule>& rules,
                          const ExceptionStore::Map& exceptions, bool detail)
{
    const Presence presence = PresenceClassifier::classify(Time::parseIso(r.lastSeen), now, r.intervalMinutes);
    Json counts;
    const Json findings =
        findingsJson(r.id, RuleEngine::evaluateAll(rules, objectOf(r.facts), r.groups), exceptions, &counts);
    Json json;

    json.set("agent", r.agent).set("compliance", counts);

    if (detail)
    {
        json.set("facts", objectOf(r.facts)).set("findings", findings);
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
    const auto rules = loadRules();
    const auto exceptions = ExceptionStore(m_db).inForce(now);

    Json out
    {
        Json::Array{}
    };

    for (const Row& r : loadRows())
    {
        Json one = toJson(r, now, rules, exceptions, false);

        if (facts)
        {
            one.set("facts", objectOf(r.facts));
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
    const auto rules = loadRules();
    const auto exceptions = ExceptionStore(m_db).inForce(now);

    Json out
    {
        Json::Array{}
    };

    std::int64_t undetermined = 0;

    for (const Row& r : loadRows())
    {
        const Finding finding = RuleEngine::evaluateExpr(expr, objectOf(r.facts));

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
    const auto rules = loadRules();

    if (id.empty())
    {
        return {};
    }

    for (const Row& r : loadRows(id))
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

Json MachineStore::rules() const
{
    Json out
    {
        Json::Array{}
    };

    for (const ComplianceRule& r : loadRules())
    {
        out.push(RuleParser::toJson(r));
    }

    Json result;

    result.set("rules", std::move(out));
    return result;
}

bool MachineStore::refuse(std::string* why, const std::string& reason)
{
    if (why)
    {
        *why = reason;
    }

    return false;
}

bool MachineStore::setRules(const Json& rules, std::string* why) const
{
    if (rules.size() > std::size_t(kMaxRules))
    {
        return refuse(why, "at most " + std::to_string(kMaxRules) + " rules");
    }

    std::vector<ComplianceRule> parsed;

    std::set<std::string> seen;
    for (const Json& entry : rules.array())
    {
        std::string reason;
        const auto rule = RuleParser::fromJson(entry, &reason);

        if (!rule || seen.count(rule->id))
        {
            return refuse(why, rule ? "duplicate rule id " + rule->id : reason);
        }

        seen.insert(rule->id);
        parsed.push_back(*rule);
    }

    const auto before = loadRules();
    updraft::db::Transaction tx(m_db);

    if (!tx.started() || !ExceptionStore(m_db).dropChanged(before, parsed) || !m_db.execute("DELETE FROM rules"))
    {
        return false;
    }

    std::int64_t position = 0;
    for (const ComplianceRule& rule : parsed)
    {
        if (!m_db.execute("INSERT INTO rules(id, position, json) VALUES (?,?,?)",
                          { rule.id, position++, RuleParser::toJson(rule).dump() }))
        {
            return false;
        }
    }

    return tx.commit();
}

bool MachineStore::hasRule(const std::string& id) const
{
    const auto rows = m_db.query("SELECT 1 FROM rules WHERE id = ?", { id });

    return rows && !rows->empty();
}

Json MachineStore::complianceWith(const ComplianceRule& rule, const std::vector<Row>& rows,
                                  const std::vector<Json>& facts, const ExceptionStore::Map& exceptions)
{
    int pass = 0;
    int fail = 0;
    int unknown = 0;
    Json failing = Json::Array{};
    Json allowed = Json::Array{};

    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const Row& row = rows[i];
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
    const auto rules = loadRules();
    const auto rows = loadRows();
    std::vector<Json> facts;

    for (const Row& row : rows)
    {
        facts.push_back(objectOf(row.facts));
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
