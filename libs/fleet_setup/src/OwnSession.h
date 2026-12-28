// +--------------------------------------------------------------------------------------------------+
// | File:        OwnSession.h                                                                        |
// | Description: Sets up the fleet server as a service of the signed-in user, with launchd or        |
// |              systemd.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_setup/ServerService.h"
#include "updraft/fleet_setup/ServerUnit.h"

#include <cstdlib>
#ifndef _WIN32
#include <unistd.h>
#endif
#include <vector>

namespace updraft::fleet_setup
{

#if defined(__APPLE__) || defined(__linux__)
class OwnSession : public ServerService
{
public:
    std::string problem() const override;

    // The file first: after an interruption the next login starts the server.
    std::string replace(const Spec& s) override;

    std::string start(const Spec& s) override;

    void stop() override;

private:
    static std::string write(const Spec& s);

    static std::string home()
    {
        const char* h = std::getenv("HOME");

        return h ? h : "";
    }

    static std::string run(const std::vector<std::string>& args);
#ifdef __APPLE__
    static std::string domain() { return "gui/" + std::to_string(::getuid()); }

    static std::string file() { return home() + "/Library/LaunchAgents/" + ServerUnit::kLaunchd + ".plist"; }

    static std::string unit(const Spec& s) { return ServerUnit::launchd(s); }
#else
    static std::string file() { return home() + "/.config/systemd/user/" + ServerUnit::kSystemd; }

    static std::string unit(const Spec& s) { return ServerUnit::systemd(s); }
#endif
};

#else
class OwnSession : public ServerService
{
public:
    std::string problem() const override
    {
#ifdef _WIN32
        return "On Windows the fleet server has an installer of its own.";
#else
        return "The fleet server can't be set up on this system from here.";
#endif
    }

    std::string start(const Spec&) override { return problem(); }

    std::string replace(const Spec&) override { return problem(); }

    void stop() override {}
};

#endif

} // namespace updraft::fleet_setup
