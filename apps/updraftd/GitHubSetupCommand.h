// +--------------------------------------------------------------------------------------------------+
// | File:        GitHubSetupCommand.h                                                                |
// | Description: updraftd github-setup ...: takes the arguments after "github-setup".                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"

#include <string>
#include <vector>

// updraftd github-setup ...: takes the arguments after "github-setup".
class GitHubSetupCommand
{
public:
    static int run(const std::vector<std::string>& args);

private:
    static updraft::base::CommandLine options();
    static int fail(const std::string& why);
};
