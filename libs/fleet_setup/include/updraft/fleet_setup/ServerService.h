// +--------------------------------------------------------------------------------------------------+
// | File:        ServerService.h                                                                     |
// | Description: Keeps a fleet server running on this computer, from now on and after each login.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_setup/Export.h"

#include <memory>
#include <string>

namespace updraft::fleet_setup
{

// Keeps a fleet server running on this computer, from now on and after each login.
class UPDRAFT_FLEET_SETUP_EXPORT ServerService
{
public:
    struct Spec
    {
        std::string program;
        std::string config;
        std::string log;
    };

    virtual ~ServerService() = default;
    virtual std::string problem() const = 0;        // "" or why it can't be done here
    virtual std::string start(const Spec& s) = 0;   // "" or why not; nothing is left behind then
    virtual void stop() = 0;                        // and never again
    virtual std::string replace(const Spec& s) = 0; // another program for the one that is there; "" or why not

    static std::unique_ptr<ServerService> system(); // launchd or systemd, in this person's own session
};

} // namespace updraft::fleet_setup
