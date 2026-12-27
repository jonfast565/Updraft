#pragma once
#include "updraft/fleet_setup/Export.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::fleet_setup {

// Keeps a fleet server running on this computer, from now on and after each login.
class UPDRAFT_FLEET_SETUP_EXPORT ServerService {
public:
    struct Spec { std::string program, config, log; };
    virtual ~ServerService() = default;
    virtual std::string problem() const = 0;                 // "" or why it can't be done here
    virtual std::string start(const Spec &s) = 0;            // "" or why not; nothing is left behind then
    virtual void stop() = 0;                                 // and never again
    virtual std::string replace(const Spec &s) = 0;          // another program for the one that is there; "" or why not

    static std::unique_ptr<ServerService> system();          // launchd or systemd, in this person's own session
};

// What the two are given, and where it lies.
class UPDRAFT_FLEET_SETUP_EXPORT ServerUnit {
public:
    static constexpr const char *kLaunchd = "com.updraft.fleet-server";
    static constexpr const char *kSystemd = "updraft-fleet-server.service";
    static std::string launchd(const ServerService::Spec &s);   // "" when a path can't go in
    static std::string systemd(const ServerService::Spec &s);   // the same
};

} // namespace updraft::fleet_setup
