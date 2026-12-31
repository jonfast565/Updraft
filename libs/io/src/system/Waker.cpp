#include "Waker.h"
#ifdef _WIN32
#include "SocketWaker.h"
#else
#include "PipeWaker.h"
#endif

namespace updraft::io
{

std::unique_ptr<Waker> Waker::make()
{
#ifdef _WIN32
    return std::make_unique<SocketWaker>();
#else
    return std::make_unique<PipeWaker>();
#endif
}

} // namespace updraft::io
