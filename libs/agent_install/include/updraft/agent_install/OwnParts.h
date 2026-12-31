// +--------------------------------------------------------------------------------------------------+
// | File:        OwnParts.h                                                                          |
// | Description: The other programs of Updraft on this machine: its window, the fleet console and    |
// |              the fleet server.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/Export.h"
#include "updraft/base/Version.h"
#include "updraft/base/VersionRange.h"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace updraft::agent
{

// The other programs of Updraft on this machine: its window, the fleet console and the fleet server. One that is here
// and granted is kept up to date like the agent itself (OwnUpdate), whoever put it there. What is special about them is
// in this table and never in a manifest.
class UPDRAFT_AGENT_INSTALL_EXPORT OwnParts
{
public:
    struct Part
    {
        const char* id;   // the package's name in the catalogue, the policy and its script
        bool closedFirst; // it is replaced only while it is closed
        bool staysUp;     // a service: when it ran before, the new one has to stay up, or the version before comes back
    };

    struct Place
    {
        std::string dir;     // what its package is given as install folder
        std::string program; // the folder all of its programs are in
        std::string version; // of what is there; "" = it is not
        bool msi = false;    // Windows Installer put it there and keeps its own account of the files

        bool here() const { return !version.empty(); }
    };

    static constexpr const char* kWindow = "updraft-window";
    static constexpr const char* kConsole = "updraft-fleet";
    static constexpr const char* kServer = "updraft-fleet-server";

    static std::span<const Part> all();
    static const Part* find(std::string_view id);
    // Where it is, or would go; nothing where this system or this agent has no such part. On Windows the window comes
    // with the agent.
    static std::optional<Place> place(const Part& part, const AgentConfig& c);

private:
    static bool on(const AgentConfig& c, std::string_view system);

    static std::optional<Place> window(const AgentConfig& c);
    static std::optional<Place> console(const AgentConfig& c);
    static std::optional<Place> server(const AgentConfig& c);
    static std::optional<Place> onMac(const std::vector<std::string>& folders, const std::string& name,
                                      const std::string& identifier);
    static std::optional<Place> application(const std::string& folder, const std::string& name,
                                            const std::string& identifier);
    static std::optional<Place> folder(const std::string& dir);
    static std::optional<Place> registered(const AgentConfig& c, const std::string& name);
    static std::string valid(const std::string& version);
};

} // namespace updraft::agent
