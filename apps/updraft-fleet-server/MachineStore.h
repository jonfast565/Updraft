#pragma once
#include "ExceptionStore.h"
#include "MachineAbout.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/ComplianceRule.h"
#include "updraft/fleet/RuleEngine.h"

#include <map>
#include <set>
#include <string>
#include <vector>

// Per-machine inventory for the fleet console: telemetry entries from agents that opted in (report.telemetry, report.posture), the
// compliance rules admins edit, and the views built from them. It works on the connection FleetServer opened and reads
// the machine_state snapshots FleetServer already stores.
//
// A telemetry entry (inside POST /v1/report "reports"):
//   {"type":"telemetry", machine, platform, agent, host_groups?, label?, hostname?, check_interval_minutes?,
//    facts:{"disk.free_gb":41.5, "agent.uptime_s":86400, "os.version":"macOS 27.2", ...}}   (facts: at most kMaxFacts scalars)
// label and hostname are only present when the agent has report.identify on.
class MachineStore {
public:
    static constexpr int kMaxFacts = 80;
    static constexpr int kMaxRules = 200;
    static constexpr int kHistoryPerMetric = 500;
    static constexpr int kDefaultIntervalMinutes = 240;

    using Json = updraft::base::Json;
    using Facts = std::map<std::string, Json>;   // sorted: the stored facts keep the key order the Qt writer used

    explicit MachineStore(updraft::db::Database &db) : m_db(db) {}

    bool createTables(std::string *err) const;
    bool storeTelemetry(const Json &entry, const std::string &now) const;
    // {"type":"machine_key", machine, key:{identity, box, signature}}: public keys, passed on as they are (scripts.encryption).
    bool storeKey(const Json &entry, const std::string &now) const;
    // {"type":"trusted_keys", machine, sequence, publisher, commands[, policy, problem]}: fingerprints of the signing keys it trusts now,
    // and the serial of the last policy it accepted.
    bool storeTrust(const Json &entry, const std::string &now) const;

    std::set<std::string> known() const;                                            // the ids of machines()
    Json machines(updraft::base::TimePoint now, bool facts = false) const;        // {"machines":[...]}; facts: also what each reported about itself
    // The machines a condition (RuleLanguage::Search::expr) holds for, each with its "evidence", and in "undetermined" how
    // many it cannot be judged for: those are never listed.
    Json matching(const Json &expr, updraft::base::TimePoint now) const;
    Json machine(const std::string &id, updraft::base::TimePoint now) const;      // null when unknown
    Json history(const std::string &id, const std::string &metric) const;         // {"metric", "points":[{ts,value}]}

    Json rules() const;                                                             // {"rules":[...]}
    bool setRules(const Json &rules, std::string *why) const;                      // replaces all, or changes nothing
    // {"rules":[{id,title,pass,fail,unknown,excepted,failing:[{machine,label,evidence}],excepted_machines:[{..., reason, until, by}]}], "machines":N}
    Json compliance(updraft::base::TimePoint now) const;
    bool hasRule(const std::string &id) const;

    static bool validFacts(const Json &facts, Facts *clean);
    static bool validGroups(const Json &groups, std::vector<std::string> *out);

private:
    struct Row {
        std::string id, platform, agent, label, hostname, lastSeen;
        std::vector<std::string> groups;
        int intervalMinutes = kDefaultIntervalMinutes;
        Json key;                  // its public keys, null when it sent none
        Json trust;                // the signing keys it trusts, null when it never said: unknown, not "none"
        Facts facts;               // reported facts plus the ones derived from the snapshot
        MachineAbout::Entry about;
        Json products{Json::Array{}};   // [{product, installed, channel, install_mode, ready?, delivery?}]
    };
    std::vector<Row> loadRows() const;
    void addTelemetry(std::map<std::string, Row> &rows) const;
    void addKeys(std::map<std::string, Row> &rows) const;
    void addTrust(std::map<std::string, Row> &rows) const;
    void addAbout(std::map<std::string, Row> &rows) const;
    void addSnapshots(std::map<std::string, Row> &rows) const;
    std::vector<updraft::fleet::ComplianceRule> loadRules() const;
    static Json objectOf(const Facts &facts);
    static Json toJson(const Row &r, updraft::base::TimePoint now, const std::vector<updraft::fleet::ComplianceRule> &rules, const ExceptionStore::Map &exceptions, bool detail);
    // Applies the machine's exceptions to `findings` first.
    static Json findingsJson(const std::string &machine, std::vector<updraft::fleet::Finding> findings, const ExceptionStore::Map &exceptions, Json *counts);
    void storeHistory(const std::string &machine, const Facts &facts, const std::string &now) const;

    updraft::db::Database &m_db;
};
