// +--------------------------------------------------------------------------------------------------+
// | File:        Expect.h                                                                            |
// | Description: What the completion of a compliance rule expects next.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Unit.h"

namespace updraft::fleet
{

enum class Expect
{
    Header,
    Operand,
    Operator,
    Value,
    Unit,
    Next
};

} // namespace updraft::fleet
