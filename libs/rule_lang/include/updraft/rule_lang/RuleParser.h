// +--------------------------------------------------------------------------------------------------+
// | File:        RuleParser.h                                                                        |
// | Description: Rules come from an admin-edited JSON document, so parsing validates every field and |
// |              rejects the whole rule on any problem (with a reason) instead of guessing.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/rule_lang/ComplianceRule.h"
#include "updraft/rule_lang/Condition.h"
#include "updraft/rule_lang/Export.h"
#include "updraft/rule_lang/RuleFix.h"
#include "updraft/rule_lang/RuleOp.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::fleet
{

// Rules come from an admin-edited JSON document, so parsing validates every field and rejects the whole rule on any
// problem (with a reason) instead of guessing.
class UPDRAFT_RULE_LANG_EXPORT RuleParser
{
public:
    static std::optional<Condition> conditionFromJson(const base::Json& o, std::string* why = nullptr);
    static base::Json conditionToJson(const Condition& c);
    static bool validExpr(const base::Json& node, int depth, int* leaves, std::string* why);
    static std::optional<ComplianceRule> fromJson(const base::Json& o, std::string* why = nullptr);
    static base::Json toJson(const ComplianceRule& r);
    static std::optional<RuleFix> fixFromJson(const base::Json& o, std::string* why = nullptr);
    // The rules ({"rules": [...]}) for somebody who may not read scripts: a fix keeps its language (or its operation)
    // and loses its text (or the names). Such a copy does not parse, so saving it back is refused instead of deleting
    // the scripts.
    static base::Json withoutScripts(const base::Json& rules);
    static std::string opName(RuleOp op);
    static std::optional<RuleOp> opFromName(std::string_view name);
    // A rule value or fact as text: strings as they are, numbers in their shortest form, true/false, "" for anything
    // else.
    static std::string valueText(const base::Json& v);

private:
    static bool fail(std::string* why, const char* msg);
    static bool validValue(const base::Json& v);
    static bool isVersionOp(RuleOp op);
    static bool isPackageOp(RuleOp op);
    static bool validParts(const base::Json& parts, int depth, int* leaves, std::string* why); // of an all or any
    static std::optional<RuleFix> packagesFix(const base::Json& o, std::string* why);
};

} // namespace updraft::fleet
