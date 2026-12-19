#pragma once
#include "updraft/ipc/Export.h"

#include <cstdint>

namespace updraft::ipc {

// Who is on the other end of a connection, from the operating system (never from anything the peer sends).
struct UPDRAFT_IPC_EXPORT Peer {
    bool known = false;      // false: the OS could not tell (treat as unprivileged)
    std::int64_t uid = -1;   // POSIX
    bool sameUser = false;   // the peer runs as the same user as this process
    bool admin = false;      // root, or (Windows, untested) SYSTEM / an enabled Administrators membership

    // `handle`: a connected Unix socket's descriptor, or (Windows) the server end of a named pipe.
    static Peer of(std::intptr_t handle);
};

} // namespace updraft::ipc
