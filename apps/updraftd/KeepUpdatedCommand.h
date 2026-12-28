// +--------------------------------------------------------------------------------------------------+
// | File:        KeepUpdatedCommand.h                                                                |
// | Description: updraftd keep-updated: turns Updraft's own updates on for a computer without a      |
// |              fleet, as the window asked.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/OwnSetup.h"
#include "updraft/base/CommandLine.h"

#include <functional>
#include <string>

// updraftd keep-updated: turns Updraft's own updates on for a computer without a fleet, as the window asked. The token
// comes in a file only that person can read, which is gone before anything else happens.
class KeepUpdatedCommand
{
public:
    static int run(const updraft::base::CommandLine& c, updraft::Scope scope);

private:
    // Runs `job` with a connection until it calls what it is given.
    using Job = std::function<void(updraft::agent::OwnSetup& setup, std::function<void()> done)>;
    static void with(updraft::agent::OwnSetup::Place place, const Job& job);

    static int fail(const std::string& why);
    static int look(updraft::Scope scope);
    static bool readToken(const std::string& file, const std::string& sha256, std::string* token, std::string* why);
    static int turnOn(updraft::Scope scope, const std::string& token);
};
