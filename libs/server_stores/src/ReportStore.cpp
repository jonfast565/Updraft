#include "ReportStore.h"

#include "AccountStore.h"
#include "AdminTermStore.h"
#include "DiskStore.h"
#include "FileQueueStore.h"
#include "FleetFields.h"
#include "ForgottenMachines.h"
#include "HelpStore.h"
#include "MachineChanges.h"
#include "Product.h"
#include "SoftwareStore.h"
#include "SystemStore.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/db/Savepoint.h"
#include "updraft/db/Transaction.h"
#include "WakeStore.h"

#include <array>
#include <set>

using updraft::base::Json;
using updraft::base::Text;
using updraft::base::Time;
using updraft::base::Version;

namespace
{

constexpr std::array<const char*, 4> kOutcomes = { "succeeded", "failed", "rolledback", "awaiting-approval" };

}

bool ReportStore::createTables(std::string* err) const
{
    const bool ok = m_db.execute(R"(CREATE TABLE IF NOT EXISTS reports (
            id $ID, received TEXT NOT NULL, machine TEXT NOT NULL, platform TEXT, agent TEXT,
            product TEXT NOT NULL, from_version TEXT, version TEXT NOT NULL, channel TEXT, kind TEXT, automatic INTEGER,
            outcome TEXT NOT NULL, error_code TEXT, rollback INTEGER, ts TEXT))") &&
                    m_db.execute("CREATE INDEX IF NOT EXISTS idx_reports_product ON reports(product, id)") &&
                    // the latest snapshot of each machine (what it has, what is downloaded and waiting, until when)
                    m_db.execute(R"(CREATE TABLE IF NOT EXISTS machine_state (
            machine TEXT NOT NULL, product TEXT NOT NULL, received TEXT NOT NULL, platform TEXT, agent TEXT, host_groups TEXT,
            installed TEXT, channel TEXT, install_mode TEXT, ready TEXT, ready_reason TEXT, install_at TEXT, delivery TEXT,
            PRIMARY KEY (machine, product)))") &&
                    ForgottenMachines(m_db).createTables() && HelpStore(m_db).createTables() &&
                    FileQueueStore(m_db).createTables() && AdminTermStore(m_db).createTables() &&
                    MachineChanges(m_db).createTables();
    if (!ok)
    {
        if (err)
        {
            *err = m_db.lastError();
        }

        return false;
    }

    m_db.execute(
        // databases from before vendor installers; fails harmlessly when it exists
        "ALTER TABLE machine_state ADD COLUMN delivery TEXT");
    return true;
}

int ReportStore::store(const Json& reports, updraft::base::TimePoint now) const
{
    updraft::db::Transaction tx(m_db);
    const std::string stamp = Time::toIso(now);
    int accepted = 0;
    std::set<std::string> heard;

    for (const Json& entry : reports.array())
    {
        updraft::db::Savepoint sp(m_db);

        if (!storeOne(entry, stamp))
        {
            continue;
        }

        MachineChanges(m_db).note(entry, stamp);

        if (!sp.release())
        {
            continue;
        }

        ++accepted;
        heard.insert(entry["machine"].asString());
    }

    ForgottenMachines(m_db).seen(heard);
    tx.commit();
    return accepted;
}

bool ReportStore::storeOne(const Json& o, const std::string& now) const
{
    const std::string& type = o["type"].asString();

    if (type == "state")
    {
        return storeState(o, now);
    }

    if (type == "command_result")
    {
        return m_commands.results().storeResult(o, now);
    }

    if (type == "command_output")
    {
        return m_commands.results().storeOutput(o, now);
    }

    if (type == "install_log")
    {
        return m_commands.installLogs().storeInstallLog(o, now);
    }

    if (type == "telemetry")
    {
        return m_machines.reports().storeTelemetry(o, now);
    }

    if (type == "trust")
    {
        return m_machines.reports().storeTrust(o, now);
    }

    if (type == "disks")
    {
        return DiskStore(m_db).store(o, now);
    }

    if (type == "system")
    {
        return SystemStore(m_db).store(o, now);
    }

    if (type == "help_request")
    {
        return HelpStore(m_db).store(o, now);
    }

    if (type == "admin_terms")
    {
        return AdminTermStore(m_db).store(o, now);
    }

    if (type == "accounts")
    {
        return AccountStore(m_db).store(o, now);
    }

    if (type == "files")
    {
        return FileQueueStore(m_db).store(o, now);
    }

    if (type == "machine_wake")
    {
        return WakeStore(m_db).store(o, now);
    }

    if (type == "software")
    {
        return SoftwareStore(m_db).store(o, now);
    }

    if (type == "software_request")
    {
        return SoftwareStore(m_db).storeRequest(o, now);
    }

    return storeReport(o, now);
}

bool ReportStore::storeReport(const Json& o, const std::string& now) const
{
    const std::string& machine = o["machine"].asString();
    const std::string& product = o["product"].asString();
    const std::string& version = o["version"].asString();
    const std::string& outcome = o["outcome"].asString();
    const std::string& from = o["from"].asString();

    if (!FleetFields::machineId(machine) || product.empty() || !FleetFields::plainText(product, 100))
    {
        return false;
    }

    if (!Version::parse(version) || !Product::oneOf(outcome, kOutcomes))
    {
        return false;
    }

    if (!from.empty() && !Version::parse(from))
    {
        return false;
    }

    const auto field = [&o](const char* key, std::size_t units)
    {
        return FleetFields::left(o[key].asString(), units);
    };

    return m_db.execute(
        "INSERT INTO reports(received, machine, platform, agent, product, from_version, version, channel, kind, automatic, outcome, error_code, rollback, ts) "
        "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
        {
            now, machine, field("platform", 40), field("agent", 40), product, from, version, field("channel", 40),
            field("kind", 20), std::int64_t(o["automatic"].asBool()), outcome, field("error_code", 20),
            std::int64_t(o["rollback"].asBool()), field("ts", 40)
        });
}

// A state snapshot replaces everything known about that machine's products. Returns whether it was valid. A machine
// without any keeps one row with no product: its last one may just have been removed, and it is still there.
bool ReportStore::storeState(const Json& o, const std::string& now) const
{
    const std::string& machine = o["machine"].asString();
    const Json::Array& products = o["products"].array();

    if (!FleetFields::machineId(machine) || !o["products"].isArray() || products.size() > SoftwareStore::kMaxPackages)
    {
        return false;
    }

    std::vector<std::string> groups;

    for (const Json& g : o["host_groups"].array())
    {
        if (!FleetFields::name(g.asString(), 40))
        {
            return false;
        }

        groups.push_back(g.asString());
    }

    if (groups.size() > 20 || !MachineReports::validName(o) || !MachineReports::validDetails(o))
    {
        return false;
    }

    std::vector<Product> rows;

    for (const Json& p : products)
    {
        const auto product = Product::of(p);

        if (!product)
        {
            return false;
        }

        rows.push_back(*product);
    }

    if (rows.empty())
    {
        rows.emplace_back();
    }

    m_db.execute("DELETE FROM machine_state WHERE machine = ?", { machine });

    const std::string platform = FleetFields::left(o["platform"].asString(), 40);
    const std::string agent = FleetFields::left(o["agent"].asString(), 40);
    const std::string joined = Text::join(groups, ",");
    for (const Product& r : rows)
    {
        m_db.execute(
            "INSERT INTO machine_state(machine, product, received, platform, agent, host_groups, installed, channel, install_mode, ready, ready_reason, install_at, delivery) "
            "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(machine, product) DO UPDATE SET received = excluded.received, platform = excluded.platform, "
            "agent = excluded.agent, host_groups = excluded.host_groups, installed = excluded.installed, channel = excluded.channel, install_mode = excluded.install_mode, "
            "ready = excluded.ready, ready_reason = excluded.ready_reason, install_at = excluded.install_at, delivery = excluded.delivery",
            {
                machine, r.product, now, platform, agent, joined, r.installed, r.channel, r.mode, r.ready, r.reason,
                r.at, r.delivery
            });
    }

    return m_machines.reports().storeName(o) && m_machines.reports().storeDetails(o, now);
}
