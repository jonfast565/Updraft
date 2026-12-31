// +--------------------------------------------------------------------------------------------------+
// | File:        SessionAccess.h                                                                     |
// | Description: What a session with a console needs of the agent, whatever it is for.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/sealed/Link.h"

#include <functional>
#include <memory>
#include <string>

namespace updraft::agent
{

// Makes the agent's connection to the relay; the program that hosts the engine supplies it, so this library needs no
// WebSocket client of its own.
using RelayConnector = std::function<std::unique_ptr<sealed::Link>(const std::string& relay, const std::string& session,
                                                                   const std::string& ticket)>;

// What a session with a console needs of the agent, whatever it is for.
struct SessionAccess
{
    std::string reportUrl;                                              // the relay must be on the fleet server's host
    std::string machineId;                                              // hashed, as reports carry it
    const MachineIdentity* identity = nullptr;                          // signs each session's handshake; outlives this
    std::function<std::string(const std::string& session)> ticket = {}; // for the relay: it came with the command
    std::function<bool()> twoPeople = []
    {
        return false;
    }; // whether the trust file wants two people for anything
    RelayConnector connect = {};
};

} // namespace updraft::agent
