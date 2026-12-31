// +--------------------------------------------------------------------------------------------------+
// | File:        Store.h                                                                             |
// | Description: The fleet server's stores on one database, SQLite in memory or PostgreSQL, on a     |
// |              fixed clock.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../libs/fleet_server/src/Assignments.h"
#include "../../libs/fleet_server/src/MachineRegister.h"
#include "../../libs/fleet_server/src/SettingsDesk.h"
#include "../../libs/server_stores/src/AlertStore.h"
#include "../../libs/server_stores/src/AuditLog.h"
#include "../../libs/server_stores/src/CommandQueue.h"
#include "../../libs/server_stores/src/MachineStore.h"
#include "../../libs/server_stores/src/ReportStore.h"
#include "../../libs/server_stores/src/Retention.h"
#include "support/Operator.h"
#include "support/SealedScripts.h"
#include "updraft/db/Database.h"
#include "updraft/db/Engine.h"
#ifdef UPDRAFT_HAVE_POSTGRES
#include "updraft/db_postgres/PostgresDriver.h"
#endif

#include "../../libs/server_stores/src/AlertStore.h"
#include "../../libs/server_stores/src/CommandQueue.h"
#include "../../libs/server_stores/src/RemovedData.h"
#include "../../libs/server_stores/src/ReportStore.h"
#include "../../libs/server_stores/src/Retention.h"

#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace updraft::test
{

struct Store
{
    static inline const std::string kMachine = "00112233aabbccdd";
    static inline const std::string kOther = "ffeeddccbbaa9988";
    base::TimePoint now = *base::Time::parseIso("2026-12-21T12:00:00Z");

    FleetTrust trust; // a server that was given no root
    std::unique_ptr<db::Database> db;
    std::unique_ptr<MachineStore> machines;
    std::unique_ptr<CommandQueue> queue;
    std::unique_ptr<ReportStore> reports;
    std::unique_ptr<AuditLog> audit;
    std::unique_ptr<RemovedData> removed;
    std::unique_ptr<Retention> retention;

    static std::vector<std::string> urls()
    {
        std::vector<std::string> out{ "sqlite::memory:" };

#ifdef UPDRAFT_HAVE_POSTGRES
        db::PostgresDriver::install();

        if (const char* pg = std::getenv("UPDRAFT_TEST_PG_URL"))
        {
            out.push_back(pg);
        }
#endif

        return out;
    }

    explicit Store(const std::string& url, RetentionPolicy policy = {}, FleetTrust* known = nullptr)
    {
        std::string err;

        db = db::Database::open(url, &err);
        REQUIRE_MESSAGE(db, err.c_str());

        if (db->engine() == db::Engine::Postgres)
        {
            for (const char* t :
            {
                "commands", "command_results", "command_output", "install_logs", "machine_telemetry",
                "telemetry_history", "rules", "reports", "machine_state", "server_audit", "removed_data",
                "machine_keys", "machine_about", "machine_wake", "machine_disks", "machine_accounts",
                "machine_admin_terms", "machine_known", "machine_changes", "machine_trust", "rule_exceptions",
                "compliance_days", "alert_settings", "alerts", "alert_silences", "machine_lines", "forgotten_machines",
                "help_requests"
            })
            {
                REQUIRE(db->execute(std::string("DROP TABLE IF EXISTS ") + t));
            }
        }

        Retention::prepareStorage(*db);
        machines = std::make_unique<MachineStore>(*db);
        queue = std::make_unique<CommandQueue>(*db);
        reports = std::make_unique<ReportStore>(*db, *machines, *queue);
        audit = std::make_unique<AuditLog>(*db, known ? *known : trust);
        REQUIRE(reports->createTables(&err));
        REQUIRE(machines->createTables(&err));
        REQUIRE(queue->createTables(&err));
        REQUIRE(audit->createTables(&err));
        REQUIRE(MachineRegister::createTables(*db));
        REQUIRE(SettingsDesk::createTables(*db));
        REQUIRE(Assignments::createTables(*db));
        REQUIRE(AlertStore(*db).createTables());
        limit(policy);
    }

    void limit(const RetentionPolicy& policy)
    {
        std::string err;

        removed = std::make_unique<RemovedData>(*db, policy);
        retention = std::make_unique<Retention>(*db, policy);
        REQUIRE_MESSAGE(retention->createTables(&err), err.c_str());
    }

    base::TimePoint daysAgo(int days) const { return now - std::chrono::days(days); }

    static fleet::Command command(const std::string& id, std::int64_t serial, fleet::CommandAction action,
                                  base::TimePoint sent, std::chrono::minutes valid = std::chrono::hours(1))
    {
        fleet::Command currentCommand;
        currentCommand.id = id;
        currentCommand.serial = serial;
        currentCommand.issued = sent - std::chrono::minutes(1);
        currentCommand.expires = sent + valid;
        currentCommand.action = action;

        if (action == fleet::CommandAction::RunScript)
        {
            currentCommand.script.interpreter = "sh";
            currentCommand.script.body = "echo SCRIPT-BODY\n";
        }

        if (action == fleet::CommandAction::Install || action == fleet::CommandAction::Rollback)
        {
            currentCommand.product = "acme";
        }

        if (action == fleet::CommandAction::Install)
        {
            currentCommand.version = "1.2.3";
        }

        currentCommand.machines = { kMachine };
        return currentCommand;
    }

    void push(const fleet::Command& c, base::TimePoint sent) const
    {
        std::string id;
        const std::string why = queue->enqueue(SealedScripts::sign(c, Operator("", {})), sent, &id);

        REQUIRE_MESSAGE(why.empty(), why.c_str());
    }

    void script(const std::string& id, std::int64_t serial, int days) const
    {
        push(command(id, serial, fleet::CommandAction::RunScript, daysAgo(days)), daysAgo(days));
    }

    void report(base::Json entry, int days) const
    {
        REQUIRE(reports->store(base::Json(base::Json::Array{ std::move(entry) }), daysAgo(days)) == 1);
    }

    void result(const std::string& id, const std::string& outcome, const std::string& code, bool final, int days,
                const std::string& machine = kMachine) const
    {
        base::Json json;

        json.set("type", "command_result")
            .set("machine", machine)
            .set("command", id)
            .set("outcome", outcome)
            .set("code", code);

        if (final)
        {
            json.set("final", true);
        }

        report(std::move(json), days);
    }

    void output(const std::string& id, std::int64_t seq, const std::string& data, int days,
                const std::string& machine = kMachine) const
    {
        base::Json json;

        report(json.set("type", "command_output")
                   .set("machine", machine)
                   .set("command", id)
                   .set("seq", seq)
                   .set("stream", "out")
                   .set("data", data),
               days);
    }

    void install(const std::string& log, const std::string& state, int days) const
    {
        base::Json json;

        report(json.set("type", "install_log")
                   .set("machine", kMachine)
                   .set("log", log)
                   .set("product", "acme")
                   .set("version", "1.2.3")
                   .set("kind", "install")
                   .set("state", state),
               days);
    }

    void job(const std::string& machine, const std::string& version, const std::string& outcome, int days) const
    {
        base::Json json;

        report(json.set("machine", machine)
                   .set("product", "acme")
                   .set("version", version)
                   .set("outcome", outcome)
                   .set("channel", "stable"),
               days);
    }

    std::int64_t rows(const std::string& table) const { return count("SELECT COUNT(*) FROM " + table); }

    std::int64_t count(const std::string& sql, const db::Params& p = {}) const
    {
        const auto row = db->queryRow(sql, p);

        REQUIRE_MESSAGE(row, db->lastError().c_str());
        return row->integer(0);
    }

    bool has(const std::string& command) const
    {
        return count("SELECT COUNT(*) FROM commands WHERE id = ?", { command }) == 1;
    }

    bool hasOutput(const std::string& command) const
    {
        return count("SELECT COUNT(*) FROM command_output WHERE command = ?", { command }) > 0;
    }

    // A whole sweep; returns how many steps it took.
    int sweep() const
    {
        int steps = 1;

        while (retention->step(now))
        {
            REQUIRE(++steps < 10000);
        }

        REQUIRE_MESSAGE(retention->error().empty(), retention->error().c_str());
        return steps;
    }
};

} // namespace updraft::test
