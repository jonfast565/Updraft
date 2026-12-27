// +--------------------------------------------------------------------------------------------------+
// | File:        ServerCheck.h                                                                       |
// | Description: Whether the process that serves a socket may be believed, from what the operating   |
// |              system says about it.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ipc/Export.h"
#include "updraft/ipc/Peer.h"

#include <string>

namespace updraft::ipc
{

// Whether the process that serves a socket may be believed, from what the operating system says about it. A client
// asks this right after it connects, before it sends or reads anything: any program can offer a socket under a name
// the agent does not use at the moment.
class UPDRAFT_IPC_EXPORT ServerCheck
{
public:
    // "" = go on, else why not. The machine-wide agent's sockets must be served by the system (root; on Windows SYSTEM
    // or an administrator), every other name by this user or the system.
    static std::string refusal(const std::string& name, const Peer& server);
    // Whether this is the machine-wide agent. Being served by the system is not enough: on macOS launchd, which is
    // root, holds the sockets of a user's own jobs too. It must be the machine-wide name, and (POSIX) a socket file
    // only root can make.
    static bool isSystemAgent(const std::string& name, const Peer& server);
    static bool isSystemName(
        const std::string& name); // the machine-wide agent's socket, or its desktop, restart, portal or messages one
    // Why a socket name must not be used ("" = fine): POSIX, a bare name that would land in a folder everyone can
    // write.
    static std::string nameProblem(const std::string& name);
};

} // namespace updraft::ipc
