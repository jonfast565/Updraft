// +--------------------------------------------------------------------------------------------------+
// | File:        OwnPackage.h                                                                        |
// | Description: Updraft installed from its .msi (installer/updraft.wxs).                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/Export.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Updraft installed from its .msi (installer/updraft.wxs). Windows Installer keeps its own account of those files, so
// an update is the newer .msi: a release holds it as the artifact of `platform()`, beside the package for everybody
// else.
class UPDRAFT_AGENT_EXPORT OwnPackage
{
public:
    static bool isIt(const AgentConfig& c);

    static std::string platform(const AgentConfig& c) { return c.platform + "-msi"; }

    static std::string installer(const AgentConfig& c); // msiexec.exe
    // Windows Installer's copy of the package that is installed; "" when there is none.
    static std::string installed(const AgentConfig& c);
    // Where its programs are: the agent's, and Updraft Fleet's if the same package brought it.
    static std::vector<std::string> folders(const AgentConfig& c);
    static std::string window(const AgentConfig& c); // the program with the agent's window
    // Adds Updraft Fleet, which the package that is installed holds, too: "" or why not. Takes a while.
    static std::string addFleet(const AgentConfig& c);

private:
    static std::string about(const AgentConfig& c, const char* what); // what Windows Installer knows of it
    static std::string value(const AgentConfig& c, const std::string& key, const char* name);
};

} // namespace updraft::agent
