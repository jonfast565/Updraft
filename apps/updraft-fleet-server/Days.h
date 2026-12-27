// +--------------------------------------------------------------------------------------------------+
// | File:        Days.h                                                                              |
// | Description: A setting of the fleet server for how many days one kind of record is kept, with    |
// |              its recommended age.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RetentionPolicy.h"

#include <cstdlib>

struct Days
{
    const char* name;
    const char* what;
    int recommended;
    std::optional<int> RetentionPolicy::* field;
    int least = 1; // the shortest age accepted, other than 0
};
