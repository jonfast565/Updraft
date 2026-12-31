// +--------------------------------------------------------------------------------------------------+
// | File:        Way.h                                                                               |
// | Description: One command line option that picks a packages operation, whether it takes names,    |
// |              and its help.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Packages.h"

struct Way
{
    const char* option;
    updraft::fleet::Packages::Op op;
    bool names;
    const char* help;
};
