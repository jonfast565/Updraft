// +--------------------------------------------------------------------------------------------------+
// | File:        RuleException.h                                                                     |
// | Description: "This machine may fail this rule until then, because ...": it turns a Fail into     |
// |              Excepted, which is still not a pass.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/Export.h"
#include "updraft/rule_lang/ComplianceRule.h"
#include "updraft/rule_lang/Finding.h"

#include <string>
#include <string_view>

namespace updraft::fleet
{

// "This machine may fail this rule until then, because ...": it turns a Fail into Excepted, which is still not a pass.
// Whatever cannot be judged stays Unknown. It ends by itself.
struct UPDRAFT_FLEET_EXPORT RuleException
{
    static constexpr std::size_t kMaxReasonChars = 300;
    static constexpr int kMaxDays = 366;

    std::string rule;
    std::string machine;
    std::string reason;
    std::string until; // "2027-03-01": its last day, UTC
    // who made it and when, as the server noted it
    std::string by;
    std::string at;

    // {"reason", "until"} and nothing else, with an end from today to a year ahead.
    static bool read(const base::Json& body, base::TimePoint now, RuleException* out, std::string* why);
    static bool validReason(std::string_view text);
    static std::string day(base::TimePoint t);                            // "2026-12-22", UTC
    static std::optional<base::TimePoint> dayStart(std::string_view day); // nullopt when there is no such day

    bool inForce(base::TimePoint now) const { return day(now) <= until; }

    void apply(Finding* f) const; // a Fail only
    // Whether two versions of a rule ask the same of the same machines; an exception does not outlive that.
    static bool sameTest(const ComplianceRule& a, const ComplianceRule& b);

    static bool refuse(std::string* why, const std::string& reason);
};

} // namespace updraft::fleet
