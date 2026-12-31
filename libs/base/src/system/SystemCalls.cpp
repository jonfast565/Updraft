#include "SystemCalls.h"

#include "HaikuCalls.h"
#include "LinuxCalls.h"
#include "MacCalls.h"
#include "WindowsCalls.h"

namespace updraft::base
{

const SystemCalls& SystemCalls::here()
{
#if defined(_WIN32)
    static const WindowsCalls calls;
#elif defined(__APPLE__)
    static const MacCalls calls;
#elif defined(__HAIKU__)
    static const HaikuCalls calls;
#else
    static const LinuxCalls calls;
#endif

    return calls;
}

} // namespace updraft::base
