// +--------------------------------------------------------------------------------------------------+
// | File:        ChangesCommand.h                                                                    |
// | Description: updraftctl fleet changes: what changed on machines, newest first, as text, CSV or   |
// |              JSON.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// updraftctl fleet changes: what changed on machines, newest first, as text, CSV or JSON.
class ChangesCommand
{
public:
    static int run(const std::vector<std::string>& args); // after "changes"

private:
    static int bad(const std::string& why);
    static updraft::base::CommandLine options();
    // The exit code when there is nothing more to do: a usage mistake, or --help.
    static std::optional<int> readArguments(const std::vector<std::string>& args, updraft::base::CommandLine* line,
                                            std::int64_t* limit);
    static std::optional<updraft::base::Json> fetch(const updraft::base::CommandLine& line, std::int64_t limit,
                                                    std::string* why);
    static void print(const updraft::base::Json& all);
};
