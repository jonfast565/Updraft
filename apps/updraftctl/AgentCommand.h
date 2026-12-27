// +--------------------------------------------------------------------------------------------------+
// | File:        AgentCommand.h                                                                      |
// | Description: updraftctl agent ...: talks to a running updraftd over its local socket.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/ipc/Client.h"

#include <cstddef>
#include <string>
#include <vector>

struct Request;

// updraftctl agent ...: talks to a running updraftd over its local socket. Takes the arguments after "agent".
class AgentCommand
{
public:
    static int run(const std::vector<std::string>& args);

private:
    static std::string padRight(std::string s, std::size_t width);
    static std::string localTime(const std::string& iso);
    static void printJobs(const updraft::base::Json& result);
    static void printJson(const updraft::base::Json& value, int depth = 0, bool top = true);
    static void printContainer(const updraft::base::Json& container, int depth);
    static updraft::base::CommandLine options();
    static std::vector<std::string> socketNames(const updraft::base::CommandLine& line);
    static bool connect(updraft::ipc::Client& client, const std::vector<std::string>& names);
    // Sends the request, and with --wait follows its job to the end.
    static int ask(updraft::ipc::Client& client, const Request& request, const updraft::base::CommandLine& line);
    static void printResult(const updraft::base::Json& result, const updraft::base::CommandLine& line);
};
