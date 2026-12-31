// +--------------------------------------------------------------------------------------------------+
// | File:        OwnLimit.h                                                                          |
// | Description: One kind of record the fleet server removes after some days by default, with the    |
// |              option that changes how many.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RetentionPolicy.h"

#include <cstdlib>

struct OwnLimit
{
    const char* name;
    const char* what;
    int RetentionPolicy::* field;
}; // limited unless the owner says otherwise
