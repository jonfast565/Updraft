// +--------------------------------------------------------------------------------------------------+
// | File:        HelpCommand.h                                                                       |
// | Description: updraftctl fleet help: who asked for help at a machine, taking a request and        |
// |              closing it.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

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
};
