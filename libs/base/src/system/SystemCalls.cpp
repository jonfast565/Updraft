#include "SystemCalls.h"

#if defined(_WIN32)
#include "WindowsCalls.h"
#elif defined(__APPLE__)
#include "MacCalls.h"
#elif defined(__HAIKU__)
#include "HaikuCalls.h"
#else
#include "LinuxCalls.h"
#endif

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
