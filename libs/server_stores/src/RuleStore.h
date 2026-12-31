// +--------------------------------------------------------------------------------------------------+
// | File:        RuleStore.h                                                                         |
// | Description: The compliance rules that admins edit.                                              |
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

// The compliance rules that admins edit.
class RuleStore
{
public:
    static constexpr int kMaxRules = 200;

    using Json = updraft::base::Json;

    explicit RuleStore(updraft::db::Database& db)
        : m_db(db)
    {}

    std::vector<updraft::fleet::ComplianceRule> all() const;
    Json asJson() const;                                 // {"rules":[...]}
    bool set(const Json& rules, std::string* why) const; // replaces all, or changes nothing
    bool has(const std::string& id) const;

private:
    static bool refuse(std::string* why, const std::string& reason); // false, always; `why` may be null

    updraft::db::Database& m_db;
};
