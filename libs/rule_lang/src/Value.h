// +--------------------------------------------------------------------------------------------------+
// | File:        Value.h                                                                             |
// | Description: How a fact or rule value compares: as a number when it reads as one, otherwise as   |
// |              text.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/rule_lang/RuleParser.h"

namespace updraft::fleet
{

// How a fact or rule value compares: as a number when it reads as one, otherwise as text.
class Value
{
public:
    static std::string text(const base::Json& v) { return RuleParser::valueText(v); }

    static std::optional<double> number(const base::Json& v);

    // <0, 0 or >0.
    static int compare(const base::Json& a, const base::Json& b);

    // Bool facts compare as "true"/"false" text so a rule value of true matches a fact of true.
    static base::Json normalized(const base::Json& v)
    {
        return v.isBool() ? base::Json(v.asBool() ? "true" : "false") : v;
    }

private:
    static std::optional<double> parse(std::string_view s);
};

} // namespace updraft::fleet
