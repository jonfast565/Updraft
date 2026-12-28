// +--------------------------------------------------------------------------------------------------+
// | File:        Rule.h                                                                              |
// | Description: The class Rule                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::win9x
{

struct Rule
{
    PSID who;
    DWORD may;
};

} // namespace updraft::win9x
