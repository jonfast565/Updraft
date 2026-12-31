#include "SocketCalls.h"
#ifdef _WIN32
#include "WindowsSockets.h"
#else
#include "PosixSockets.h"
#endif

namespace updraft::http
{

const SocketCalls& SocketCalls::here()
{
#ifdef _WIN32
    static const WindowsSockets calls;
#else
    static const PosixSockets calls;
#endif

    return calls;
}

} // namespace updraft::http
