// +--------------------------------------------------------------------------------------------------+
// | File:        MachineStore.h                                                                      |
// | Description: Per-machine inventory for the fleet console: telemetry entries from agents that     |
// |              opted in (report.telemetry, report.posture), the compliance rules admins edit, and  |
// |              the views built from them.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ExceptionStore.h"
#include "MachineReports.h"
#include "MachineRows.h"
#include "RuleStore.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/model/FleetAdvice.h"
#include "updraft/rule_lang/ComplianceRule.h"
#include "updraft/rule_lang/Finding.h"

#include <map>
#include <set>
#include <string>
#include <vector>

// Per-machine inventory for the fleet console: telemetry entries from agents that opted in (report.telemetry,
// report.posture), the compliance rules admins edit, and the views built from them. It works on the connection
// FleetServer opened and reads the machine_state snapshots FleetServer already stores.
//
// A telemetry entry (inside POST /v1/report "reports"):
//   {"type":"telemetry", machine, platform, agent, host_groups?, label?, hostname?, check_interval_minutes?,
//    facts:{"disk.free_gb":41.5, "agent.uptime_s":86400, "os.version":"macOS 27.2", ...}}   (facts: at most kMaxFacts
//    scalars)
// label and hostname are only present when the agent has report.identify on.
class MachineStore
{
public:
    using Json = updraft::base::Json;
    using Facts = MachineRows::Facts;

    explicit MachineStore(updraft::db::Database& db)
        : m_db(db),
          m_rows(db),
          m_reports(db),
          m_rules(db)
    {}

    const MachineReports& reports() const { return m_reports; }

    const RuleStore& rules() const { return m_rules; }

    bool createTables(std::string* err) const;

    struct Contact
    {
        std::string id;
        std::string name;
        std::string lastSeen;
        int intervalMinutes = 0;
        std::set<std::string> tags;
    }; // 0 = it does not say

    std::vector<Contact> contacts() const; // of machines(), without what they reported
    // How each rule judges each machine, exceptions applied; of one machine, or all.
    std::map<std::string, std::vector<updraft::fleet::Finding>> findings(const std::string& only,
                                                                         updraft::base::TimePoint now) const;

    updraft::FleetAdvice advice(const std::string& machine,
                                updraft::base::TimePoint now) const; // the rules it fails that are to be shown on it

    std::set<std::string> known() const; // the ids of machines()
    Json machines(updraft::base::TimePoint now,
                  bool facts = false) const; // {"machines":[...]}; facts: also what each reported about itself
    // The machines a condition (RuleLanguage::Search::expr) holds for, each with its "evidence", and in "undetermined"
    // how many it cannot be judged for: those are never listed.
    Json matching(const Json& expr, updraft::base::TimePoint now) const;
    Json machine(const std::string& id, updraft::base::TimePoint now) const; // null when unknown
    std::vector<std::string>
    products(const std::string& id) const; // the names of what it has or could have, as it said last
    Json history(const std::string& id, const std::string& metric) const; // {"metric", "points":[{ts,value}]}

    // {"rules":[{id,title,pass,fail,unknown,excepted,failing:[{machine,label,evidence}],excepted_machines:[{...,
    // reason, until, by}]}], "machines":N}
    Json compliance(updraft::base::TimePoint now) const;

private:
    static void applyExceptions(const std::string& machine, const ExceptionStore::Map& exceptions,
                                std::vector<updraft::fleet::Finding>* findings);
    // The rules that this machine fails and that are to be shown on it.
    static void addAdvice(const MachineRows::Row& row, const std::vector<updraft::fleet::ComplianceRule>& rules,
                          updraft::FleetAdvice* out);
    // What compliance() says of one rule; `facts`: of each of `rows`, in the same order.
    static Json complianceWith(const updraft::fleet::ComplianceRule& rule, const std::vector<MachineRows::Row>& rows,
                               const std::vector<Json>& facts, const ExceptionStore::Map& exceptions);
    static Json toJson(const MachineRows::Row& r, updraft::base::TimePoint now,
                       const std::vector<updraft::fleet::ComplianceRule>& rules, const ExceptionStore::Map& exceptions,
                       bool detail);
    // Applies the machine's exceptions to `findings` first.
    static Json findingsJson(const std::string& machine, std::vector<updraft::fleet::Finding> findings,
                             const ExceptionStore::Map& exceptions, Json* counts);

    updraft::db::Database& m_db;
    MachineRows m_rows;
    MachineReports m_reports;
    RuleStore m_rules;
};
