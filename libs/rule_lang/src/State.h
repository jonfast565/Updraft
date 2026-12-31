// +--------------------------------------------------------------------------------------------------+
// | File:        State.h                                                                             |
// | Description: Where completion stands in a compliance rule: what comes next and for which field.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Expect.h"
#include "updraft/rule_lang/FieldDef.h"

namespace updraft::fleet
{

struct State
{
    Expect expect = Expect::Header;
    const FieldDef* field = nullptr; // the field a pending operator/value/unit belongs to
    std::vector<std::string> header; // what the rule header allows next
};

} // namespace updraft::fleet
