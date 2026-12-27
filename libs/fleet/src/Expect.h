// +--------------------------------------------------------------------------------------------------+
// | File:        Expect.h                                                                            |
// | Description: What the completion of a compliance rule expects next.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Unit.h"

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
