// +--------------------------------------------------------------------------------------------------+
// | File:        AlertsCommand.h                                                                     |
// | Description: updraftctl fleet alerts: what the fleet server raised an alert for, and saying that |
// |              somebody has seen it.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <string>
#include <vector>

// updraftctl fleet alerts: what the fleet server raised an alert for, and saying that somebody has seen it.
class AlertsCommand
{
public:
    static int run(const std::vector<std::string>& args); // after "alerts"

private:
    static int bad(const std::string& why);
    static int fail(const std::string& why);
    static void print(const updraft::base::Json& a);
};
