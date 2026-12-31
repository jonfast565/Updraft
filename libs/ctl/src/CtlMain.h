// +--------------------------------------------------------------------------------------------------+
// | File:        CtlMain.h                                                                           |
// | Description: The command line of updraftctl: finds the command that is asked for and runs it.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

// The command line of updraftctl: finds the command that is asked for and runs it.
class CtlMain
{
public:
    static int run(const std::vector<std::string>& args);

private:
    using Command = std::function<int(const std::vector<std::string>&)>;

    static void usage();
    static const std::map<std::string, Command, std::less<>>& commands();
    static int runCommand(const std::vector<std::string>& args);
};
