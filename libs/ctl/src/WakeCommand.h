// +--------------------------------------------------------------------------------------------------+
// | File:        WakeCommand.h                                                                       |
// | Description: updraftctl fleet wake ID...: asks the server which machine can wake them, then      |
// |              pushes one signed wake command per network.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/fleet/WakePlan.h"

#include <string>
#include <vector>

// updraftctl fleet wake ID...: asks the server which machine can wake them, then pushes one signed wake command per
// network.
class WakeCommand
{
public:
    static int run(const std::vector<std::string>& args); // the arguments after "wake"

private:
    static int fail(const std::string& why);
    static updraft::base::CommandLine options();
    static std::vector<std::string> pushArgs(const updraft::base::CommandLine& p,
                                             const updraft::fleet::WakePlan::Send& s);
};
