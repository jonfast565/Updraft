// +--------------------------------------------------------------------------------------------------+
// | File:        StateName.h                                                                         |
// | Description: A result state with its stored name and its label.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Row.h"

namespace updraft::results
{

struct StateName
{
    using State = Row::State;

    State state;
    const char* name;
    const char* label;
};

} // namespace updraft::results
