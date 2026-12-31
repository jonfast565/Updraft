// +--------------------------------------------------------------------------------------------------+
// | File:        TextField.h                                                                         |
// | Description: A catalogue field and the updraftctl command line option that sets it.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdlib>

struct TextField
{
    const char* option;
    const char* field;
};
