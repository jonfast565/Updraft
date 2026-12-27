// +--------------------------------------------------------------------------------------------------+
// | File:        AccessKeysCommand.h                                                                 |
// | Description: updraftctl fleet access-keys: keys that let a program (an AI client at /mcp) use    |
// |              the fleet server in one's name.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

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
};
