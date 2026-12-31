// +--------------------------------------------------------------------------------------------------+
// | File:        Lang.h                                                                              |
// | Description: The compliance rule language behind plain types of the tests: parse, tokenize,      |
// |              print and complete.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Compl.h"
#include "Diag.h"
#include "Parsed.h"
#include "Tok.h"
#include "updraft/rule_lang/Diagnostic.h"
#include "updraft/rule_lang/FieldType.h"
#include "updraft/rule_lang/RuleLanguage.h"
#include "updraft/rule_lang/RuleSchema.h"

#include <cassert>
#include <string>
#include <vector>

using namespace updraft::fleet;

class Lang
{
public:
    static Diag diag(const Diagnostic& d) { return { d.offset, d.length, d.line, d.column, d.message }; }

    static Parsed parse(const std::string& t);

    static std::vector<Tok> tokenize(const std::string& t);

    static std::string print(const std::vector<ComplianceRule>& rules, std::vector<std::string>* unwritable = nullptr);

    static std::optional<std::string> printRule(const ComplianceRule& r)
    {
        const auto currentPrintRule = RuleLanguage::printRule(r);

        return currentPrintRule ? std::optional<std::string>(*currentPrintRule) : std::nullopt;
    }

    static Compl complete(const std::string& before);

    static std::string markdown() { return RuleSchema::markdown(); }

    static std::vector<std::string> keywords();

    static bool allows(FieldType t, const std::string& op) { return RuleSchema::allows(t, op); }
};
