// +--------------------------------------------------------------------------------------------------+
// | File:        Parsed.h                                                                            |
// | Description: The rules and errors that came of parsing a text in the compliance rule language.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Diag.h"
#include "updraft/rule_lang/ComplianceRule.h"

#include <cassert>
#include <vector>

using namespace updraft::fleet;

struct Parsed
{
    std::vector<ComplianceRule> rules;
    std::vector<Diag> errors;

    bool ok() const { return errors.empty(); }
};
