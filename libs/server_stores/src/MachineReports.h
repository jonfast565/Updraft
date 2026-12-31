// +--------------------------------------------------------------------------------------------------+
// | File:        MachineReports.h                                                                    |
// | Description: Takes in what machines say about themselves.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MachineAbout.h"
#include "MachineRows.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/rule_lang/ComplianceRule.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

// Takes in what machines say about themselves.
class MachineReports
{
public:
    static constexpr int kMaxFacts = 80;
    static constexpr int kHistoryPerMetric = 500;
    static constexpr std::size_t kMostMetrics = 100; // of one machine, which names them itself

    using Json = updraft::base::Json;
    using Facts = MachineRows::Facts;

    explicit MachineReports(updraft::db::Database& db)
        : m_db(db)
    {}

    static bool validFacts(const Json& facts, Facts* clean);
    static bool validGroups(const Json& groups, std::vector<std::string>* out);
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

private:
    void storeHistory(const std::string& machine, const Facts& facts, const std::string& now) const;

    updraft::db::Database& m_db;
};
