// +--------------------------------------------------------------------------------------------------+
// | File:        Peer.h                                                                              |
// | Description: Who is on the other end of a connection, from the operating system (never from      |
// |              anything the peer sends).                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ipc/Export.h"

#include <cstdint>
#include <string>
#include <vector>

namespace updraft::ipc
{

// Who is on the other end of a connection, from the operating system (never from anything the peer sends).
struct UPDRAFT_IPC_EXPORT Peer
{
    bool known = false;        // false: the OS could not tell (treat as unprivileged)
    std::int64_t uid = -1;     // POSIX
    bool sameUser = false;     // the peer runs as the same user as this process
    bool admin = false;        // root, or (Windows, untested) SYSTEM / an enabled Administrators membership
    std::int64_t session = -1; // Windows: the logon session the peer runs in
    std::string user;          // who it is, for counting: the uid, or (Windows) the SID

    // `handle`: a connected Unix socket's descriptor, or (Windows) the server end of a named pipe.
    static Peer of(std::intptr_t handle);
    // Windows: whether who wrote what was read last is that peer. Its process may have ended, and another one have its
    // number.
    static bool stillWrites(std::intptr_t handle, const Peer& peer);
    // The account's name, by the system; "" when it has none.
    static std::string nameOf(const Peer& peer);
    // The name of an account of this computer that is this one and no other; "" for one of a domain, or one that shares
    // its number.
    static std::string localAccount(const Peer& peer);
    // The other way round: who serves the connection `handle` was opened to. Windows takes the owner of the pipe
    // itself, since an ordinary user may not look into the system's processes.
    static Peer server(std::intptr_t handle);

#ifdef _WIN32
private:
    void readTokens(void* theirs, void* own); // the peer's token and this process's
    static bool hasAdministrators(const std::vector<char>& groups);
#endif
};

} // namespace updraft::ipc
