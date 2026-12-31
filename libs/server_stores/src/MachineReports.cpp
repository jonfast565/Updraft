#include "MachineReports.h"

#include "FleetFields.h"

#include "updraft/base/Text.h"
#include "updraft/model/ComputerDetails.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/rule_lang/MachineTags.h"

#include <algorithm>
#include <set>

using namespace updraft::fleet;
using updraft::base::Text;
using Json = updraft::base::Json;

// Facts are scalars only (a string up to 120 characters, a number or a bool), so one agent cannot bloat the store.
bool MachineReports::validFacts(const Json& facts, Facts* clean)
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

bool MachineReports::validGroups(const Json& groups, std::vector<std::string>* out)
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

bool MachineReports::storeTelemetry(const Json& o, const std::string& now) const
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

    const auto interval = o["check_interval_minutes"].integer().value_or(MachineRows::kDefaultIntervalMinutes);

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
                std::int64_t(interval), MachineRows::objectOf(facts).dump()
            }))
    {
        return false;
    }

    storeHistory(machine, facts, now);
    return true;
}

bool MachineReports::validName(const Json& report)
{
    return FleetFields::plainText(report["label"].asString(), 60) &&
           FleetFields::plainText(report["hostname"].asString(), 100);
}

// What it is called comes with what is installed. A machine that says no name any more has none.
bool MachineReports::storeName(const Json& report) const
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

bool MachineReports::validDetails(const Json& report)
{
    return report["computer"].isNull() || updraft::ComputerDetails::read(report["computer"]);
}

bool MachineReports::storeDetails(const Json& report, const std::string& now) const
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

void MachineReports::seenFrom(const std::string& machine, const std::string& address, const std::string& now) const
{
    m_db.execute("UPDATE machine_details SET seen_from = ?, seen_at = ? WHERE machine = ?", { address, now, machine });
}

bool MachineReports::storeTrust(const Json& o, const std::string& now) const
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

void MachineReports::storeHistory(const std::string& machine, const Facts& facts, const std::string& now) const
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
