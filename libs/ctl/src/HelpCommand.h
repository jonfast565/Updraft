// +--------------------------------------------------------------------------------------------------+
// | File:        HelpCommand.h                                                                       |
// | Description: updraftctl fleet help: who asked for help at a machine, taking a request and        |
// |              closing it.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <optional>
#include <string>
#include <vector>

// updraftctl fleet help: who asked for help at a machine, taking a request and closing it.
class HelpCommand
{
public:
    static int run(const std::vector<std::string>& args); // after "help"

private:
    static int bad(const std::string& why);
    static int fail(const std::string& why);
    static void line(const std::string& text);
    static void print(const updraft::base::Json& r);
    static updraft::base::CommandLine options();
    // The exit code when there is nothing more to do: a usage mistake, or --help.
    static std::optional<int> readArguments(const std::vector<std::string>& args, updraft::base::CommandLine* line);
    static int change(const updraft::base::CommandLine& line, const std::string& server, const std::string& token);
    static int list(const updraft::base::CommandLine& line, const std::string& server, const std::string& token);
};
