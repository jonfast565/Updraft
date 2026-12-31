// +--------------------------------------------------------------------------------------------------+
// | File:        ExceptionStore.h                                                                    |
// | Description: The exceptions operators made from compliance rules.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db/Database.h"
#include "updraft/fleet/RuleException.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

// The exceptions operators made from compliance rules. Kept apart from the rules, because saving those rewrites them
// all.
class ExceptionStore
{
public:
    using RuleException = updraft::fleet::RuleException;
    using TimePoint = updraft::base::TimePoint;
    using Key = std::pair<std::string, std::string>; // rule, machine
    using Map = std::map<Key, RuleException>;
    static constexpr std::int64_t kMax = 5000;

    explicit ExceptionStore(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;

    Map all() const;
    Map inForce(TimePoint now) const;
    bool save(const RuleException& e, std::string* why) const;              // replaces an earlier one
    bool remove(const std::string& rule, const std::string& machine) const; // false when there was none
    std::vector<RuleException> takeEnded(TimePoint now) const;              // removes those whose last day is over
    // Inside setRules' transaction: those of rules that are gone or ask something else now.
    bool dropChanged(const std::vector<updraft::fleet::ComplianceRule>& before,
                     const std::vector<updraft::fleet::ComplianceRule>& after) const;

private:
    updraft::db::Database& m_db;
};
