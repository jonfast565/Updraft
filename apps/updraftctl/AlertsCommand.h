// +--------------------------------------------------------------------------------------------------+
// | File:        AlertsCommand.h                                                                     |
// | Description: updraftctl fleet alerts: what the fleet server raised an alert for, and saying that |
// |              somebody has seen it.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <optional>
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
    static void printAll(const updraft::base::Json& all);
    static updraft::base::CommandLine options();
    // The exit code when there is nothing more to do: a usage mistake, or --help.
    static std::optional<int> readArguments(const std::vector<std::string>& args, updraft::base::CommandLine* line);
    static void addUnseen(const updraft::base::Json& all, updraft::base::Json* ids);
    static int acknowledge(const updraft::base::Json& ids, const std::string& server, const std::string& token);
};
