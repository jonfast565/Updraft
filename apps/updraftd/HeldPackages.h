// +--------------------------------------------------------------------------------------------------+
// | File:        HeldPackages.h                                                                      |
// | Description: The system's packages that the agent of one configuration holds at their version:   |
// |              they stay held after it is gone, unless somebody lifts that.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/state/StateDb.h"

#include <string>

// The system's packages that the agent of one configuration holds at their version: they stay held after it is gone,
// unless somebody lifts that.
class HeldPackages
{
public:
    static int print(const std::string& configPath); // one on each line
    static void letGo(const std::string& configPath);

private:
    // The state database of this configuration, if there is one.
    static bool openState(const std::string& configPath, updraft::StateDb* db, std::string* manager);
};
