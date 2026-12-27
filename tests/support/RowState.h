// +--------------------------------------------------------------------------------------------------+
// | File:        RowState.h                                                                          |
// | Description: The columns and rows of the running data-driven test case, and which row is being   |
// |              run.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Rows.h"

#include <cstdlib>

namespace updraft::test
{

struct RowState
{
    Rows::Table local;
    Rows::Table global;
    bool collectGlobal = false;
    const Rows::Entry* globalRow = nullptr;
    const Rows::Entry* localRow = nullptr;
};

} // namespace updraft::test
