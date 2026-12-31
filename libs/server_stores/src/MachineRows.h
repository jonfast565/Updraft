// +--------------------------------------------------------------------------------------------------+
// | File:        MachineRows.h                                                                       |
// | Description: Everything that is known of each machine, put together from the tables it is in.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MachineAbout.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/rule_lang/ComplianceRule.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

// Everything that is known of each machine, put together from the tables it is in.
class MachineRows
{
public:
    static constexpr int kDefaultIntervalMinutes = 240;

    using Json = updraft::base::Json;
    using Facts = std::map<std::string, Json>; // sorted: the stored facts keep the key order the Qt writer used

    explicit MachineRows(updraft::db::Database& db)
        : m_db(db)
    {}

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
    static Json objectOf(const Facts& facts);

private:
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

    updraft::db::Database& m_db;
};
