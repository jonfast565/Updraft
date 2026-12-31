// +--------------------------------------------------------------------------------------------------+
// | File:        RuleLanguage.h                                                                      |
// | Description: The language of compliance rules: parses text into rules or a search condition, and |
// |              prints rules back.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/ComplianceRule.h"
#include "updraft/rule_lang/Diagnostic.h"
#include "updraft/rule_lang/Export.h"
#include "updraft/rule_lang/Token.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The rule language. Rules read like sentences and compile to the same ComplianceRule the JSON form carries.
//
//   file      = { rule } ;
//   rule      = "rule" id [ string ] [ "for" "group" string ] ":" expr ;
//   expr      = and { "or" and } ;
//   and       = unary { "and" unary } ;
//   unary     = "not" unary | "(" expr ")" | condition ;
//   condition = path ( "exists" | "missing" | op value ) ;
//   op        = "==" | "!=" | "<" | "<=" | ">" | ">=" | "contains" | "startswith" ;   (which ones depends on the type)
//   value     = string | number | version | "true" | "false" | number unit ;           (which one depends on the type)
//   path      = object "." field | object "." name "." field ;                         (see RuleSchema)
//   comment   = "#" { any } end-of-line ;
//
//   rule disk-space "10 GB free": disk.free >= 10 GB
//   rule agent-current "Agent is current" for group "lab": agent.version >= 1.2.0 and not os.kernel startswith "20."
//
// Strict: the whole text parses or nothing is returned. Every problem carries its position; an unknown name, an
// operator the field's type does not allow, a value of the wrong type or a missing unit is an error, never a guess.
// Text is UTF-8; positions (offset, length, column) count UTF-16 units, the unit text editors index by.

namespace updraft::fleet
{

class UPDRAFT_RULE_LANG_EXPORT RuleLanguage
{
public:
    static constexpr int kMaxChars = 64 * 1024; // UTF-16 units
    static constexpr int kMaxRules = 200;

    struct Result
    {
        std::vector<ComplianceRule> rules; // empty unless there are no errors
        std::vector<Diagnostic> errors;    // in text order

        bool ok() const { return errors.empty(); }
    };

    static Result parse(std::string_view text);

    // One condition on its own, as somebody searches with it: exactly one `expr`, up to the end of the text.
    static constexpr int kMaxConditionChars = 2000;

    struct UPDRAFT_RULE_LANG_EXPORT Search
    {
        base::Json expr; // as ComplianceRule::expr, a single leaf included; null unless there are no errors
        std::vector<Diagnostic> errors;

        bool ok() const { return errors.empty(); }

        std::string problem() const; // the first error with its place, "" when ok
    };

    static Search parseCondition(std::string_view text);
    // Tokens in text order, comments included; lexical problems are appended to `errors` when given.
    static std::vector<Token> tokenize(std::string_view text, std::vector<Diagnostic>* errors = nullptr);
    // Rules back as text. A rule that reads facts outside the schema cannot be written; `unwritable` names those.
    static std::string print(const std::vector<ComplianceRule>& rules, std::vector<std::string>* unwritable = nullptr);
    static std::optional<std::string> printRule(const ComplianceRule& rule);
};

} // namespace updraft::fleet
