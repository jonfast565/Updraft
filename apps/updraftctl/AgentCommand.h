// +--------------------------------------------------------------------------------------------------+
// | File:        AgentCommand.h                                                                      |
// | Description: updraftctl agent ...: talks to a running updraftd over its local socket.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <cstddef>
#include <string>
#include <vector>

// updraftctl agent ...: talks to a running updraftd over its local socket. Takes the arguments after "agent".
class AgentCommand
{
public:
    static int run(const std::vector<std::string>& args);

private:
    static std::string padRight(std::string s, std::size_t width);
    static std::string localTime(const std::string& iso);
    static void printJobs(const updraft::base::Json& result);
    static void printJson(const updraft::base::Json& j, int depth = 0, bool top = true);
};
