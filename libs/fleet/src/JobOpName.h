// +--------------------------------------------------------------------------------------------------+
// | File:        JobOpName.h                                                                         |
// | Description: The word under which an operation on a running job is written.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/JobControl.h"

#include <cctype>

namespace updraft::fleet
{

struct JobOpName
{
    JobControl::Op op;
    const char* name;
};

} // namespace updraft::fleet
