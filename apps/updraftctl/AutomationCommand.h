// +--------------------------------------------------------------------------------------------------+
// | File:        AutomationCommand.h                                                                 |
// | Description: updraftctl fleet automation: whether the fleet server signs commands without a      |
// |              person, and stopping that.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <string>
#include <vector>

// updraftctl fleet automation: whether the fleet server signs commands without a person, and stopping that.
class AutomationCommand
{
public:
    static int run(const std::vector<std::string>& args); // after "automation"

private:
    static int bad(const std::string& why);
    static void print(const updraft::base::Json& a);
};
