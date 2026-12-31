// +--------------------------------------------------------------------------------------------------+
// | File:        AccessKeysCommand.h                                                                 |
// | Description: updraftctl fleet access-keys: keys that let a program (an AI client at /mcp) use    |
// |              the fleet server in one's name.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <optional>
#include <string>
#include <vector>

// updraftctl fleet access-keys: keys that let a program (an AI client at /mcp) use the fleet server in one's name.
class AccessKeysCommand
{
public:
    static int run(const std::vector<std::string>& args); // after "access-keys"

private:
    static int bad(const std::string& why);
    static int fail(const std::string& why);
    static std::string joined(const updraft::base::Json& list);
    static void print(const updraft::base::Json& k);
    static int make(const updraft::base::CommandLine& p, const std::string& server, const std::string& token);
    static int end(const std::string& id, const std::string& server, const std::string& token);
    static int list(const updraft::base::CommandLine& line, const std::string& server, const std::string& token);
    static void printNote(const updraft::base::Json& all);
    static updraft::base::CommandLine options();
    // The exit code when there is nothing more to do: a usage mistake, or --help.
    static std::optional<int> readArguments(const std::vector<std::string>& args, updraft::base::CommandLine* line);
};
