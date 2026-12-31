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
#include "MachineAbout.h"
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
    static constexpr int kMaxFacts = 80;
    static constexpr int kMaxRules = 200;
    static constexpr int kHistoryPerMetric = 500;
    static constexpr std::size_t kMostMetrics = 100; // of one machine, which names them itself
    static constexpr int kDefaultIntervalMinutes = 240;

    using Json = updraft::base::Json;
    using Facts = std::map<std::string, Json>; // sorted: the stored facts keep the key order the Qt writer used

    explicit MachineStore(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables(std::string* err) const;
    bool storeTelemetry(const Json& entry, const std::string& now) const;
    static bool validName(const Json& report);
    bool storeName(const Json& report) const; // of a state report
    static bool validDetails(const Json& report);
    bool storeDetails(const Json& report,
                      const std::string& now) const; // of a state report: none any more, and what was known goes
    void seenFrom(const std::string& machine, const std::string& address,
                  const std::string& now) const; // only of one that sends its details
    // {"type":"trust", machine, root, serial[, policy, problem]}: the root it was set up with (fingerprint), the serial
    // of its trust file (0 = it has none), and that of the last policy it accepted.
    bool storeTrust(const Json& entry, const std::string& now) const;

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

    Json rules() const;                                       // {"rules":[...]}
    bool setRules(const Json& rules, std::string* why) const; // replaces all, or changes nothing
    // {"rules":[{id,title,pass,fail,unknown,excepted,failing:[{machine,label,evidence}],excepted_machines:[{...,
    // reason, until, by}]}], "machines":N}
    Json compliance(updraft::base::TimePoint now) const;
    bool hasRule(const std::string& id) const;

    static bool validFacts(const Json& facts, Facts* clean);
    static bool validGroups(const Json& groups, std::vector<std::string>* out);

private:
    struct Row
    {
        std::string id;
        std::string platform;
        std::string agent;
        std::string label;
        std::string hostname;
        std::string lastSeen;
        std::vector<std::string> groups;
        int intervalMinutes = kDefaultIntervalMinutes;
        Json computer;   // ComputerDetails, with "seen_from" and "seen_at"; null when it sends none
        Json trust;      // which trust file it has, null when it never said: unknown, not "none"
        Json software;   // what was chosen from the catalogue, null when it never said
        Json disks;      // DiskReport, null when it sends none
        Json system;     // SystemReport::States, the same
        Json lacks;      // fleet::Abilities: what its system can't do; null when it never said
        Json accounts;   // AccountReport, the same
        Json adminTerms; // [AdminTerm], the newest first; null when there never was one
        Facts facts;     // reported facts plus the ones derived from the snapshot
        MachineAbout::Entry about;
        Json products
        {
            Json::Array{}
        }; // [{product, installed, channel, install_mode, ready?, delivery?}]
    };

    // Of one machine, or of each: the same rows either way.
    std::vector<Row> loadRows(const std::string& only = {}) const;
    std::optional<updraft::db::Rows> rowsOf(const std::string& select, const std::string& only,
                                            const char* order = "") const;
    void addTelemetry(std::map<std::string, Row>& rows, const std::string& only) const;
    void addTrust(std::map<std::string, Row>& rows, const std::string& only) const;
    void addDetails(std::map<std::string, Row>& rows, const std::string& only) const;
    static void addComputerFacts(const Json& details, Facts* facts);
    void addNames(std::map<std::string, Row>& rows, const std::string& only) const;
    void addDisks(std::map<std::string, Row>& rows, const std::string& only) const;
    void addAbilities(std::map<std::string, Row>& rows, const std::string& only) const;
    void addSystem(std::map<std::string, Row>& rows, const std::string& only) const;
    void addAccounts(std::map<std::string, Row>& rows, const std::string& only) const;
    void addSoftware(std::map<std::string, Row>& rows, const std::string& only) const;
    void addAbout(std::map<std::string, Row>& rows, const std::string& only) const;
    void addSnapshots(std::map<std::string, Row>& rows, const std::string& only) const;
    std::vector<updraft::fleet::ComplianceRule> loadRules() const;
    static Json objectOf(const Facts& facts);
    static bool refuse(std::string* why, const std::string& reason); // false, always; `why` may be null
    static void applyExceptions(const std::string& machine, const ExceptionStore::Map& exceptions,
                                std::vector<updraft::fleet::Finding>* findings);
    // The rules that this machine fails and that are to be shown on it.
    static void addAdvice(const Row& row, const std::vector<updraft::fleet::ComplianceRule>& rules,
                          updraft::FleetAdvice* out);
    // What compliance() says of one rule; `facts`: of each of `rows`, in the same order.
    static Json complianceWith(const updraft::fleet::ComplianceRule& rule, const std::vector<Row>& rows,
                               const std::vector<Json>& facts, const ExceptionStore::Map& exceptions);
    static Json toJson(const Row& r, updraft::base::TimePoint now,
                       const std::vector<updraft::fleet::ComplianceRule>& rules, const ExceptionStore::Map& exceptions,
                       bool detail);
    // Applies the machine's exceptions to `findings` first.
    static Json findingsJson(const std::string& machine, std::vector<updraft::fleet::Finding> findings,
                             const ExceptionStore::Map& exceptions, Json* counts);
    void storeHistory(const std::string& machine, const Facts& facts, const std::string& now) const;

    updraft::db::Database& m_db;
};
