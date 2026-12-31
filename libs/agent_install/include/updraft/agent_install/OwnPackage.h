// +--------------------------------------------------------------------------------------------------+
// | File:        OwnPackage.h                                                                        |
// | Description: Updraft installed from its .msi (installer/updraft.wxs).                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/Export.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Updraft installed from its .msi (installer/updraft.wxs). Windows Installer keeps its own account of those files, so
// an update is the newer .msi: a release holds it as the artifact of `platform()`, beside the package for everybody
// else.
class UPDRAFT_AGENT_INSTALL_EXPORT OwnPackage
{
public:
    static constexpr const char* kDeb = "updraft-agent"; // what dpkg calls it

    static bool isIt(const AgentConfig& c);  // an .msi: the agent, and Updraft Fleet with it if that was ticked
    static bool isDeb(const AgentConfig& c); // a .deb, which has the agent alone

    // What a release calls the file this agent updates with.
    static std::string platform(const AgentConfig& c)
    {
        return c.platform + (isIt(c) ? "-msi" : isDeb(c) ? "-deb" : "");
    }

    static std::string installer(const AgentConfig& c); // msiexec.exe or apt-get
    static bool debIsHeld(const AgentConfig& c);        // a person keeps it at its version
    // Windows Installer's copy of the package that is installed; "" when there is none.
    static std::string installed(const AgentConfig& c);
    // Where its programs are: the agent's, and Updraft Fleet's if the same package brought it.
    static std::vector<std::string> folders(const AgentConfig& c);
    static std::string window(const AgentConfig& c); // the program with the agent's window
    // Adds Updraft Fleet, which the package that is installed holds, too: "" or why not. Takes a while.
    static std::string addFleet(const AgentConfig& c);

private:
    static std::string toolsDir(const AgentConfig& c); // a sandbox has tools of its own
    static bool dpkgHasIt(const AgentConfig& c);
    static std::string about(const AgentConfig& c, const char* what); // what Windows Installer knows of it
    static std::string value(const AgentConfig& c, const std::string& key, const char* name);
};

} // namespace updraft::agent
