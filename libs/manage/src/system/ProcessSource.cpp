#include "ProcessSource.h"

#if defined(_WIN32)
#include "WindowsProcesses.h"
#elif defined(__APPLE__)
#include "MacProcesses.h"
#elif defined(__HAIKU__)
#include "HaikuProcesses.h"
#else
#include "LinuxProcesses.h"
#endif

namespace updraft::manage
{

const ProcessSource& ProcessSource::here()
{
#if defined(_WIN32)
    static const WindowsProcesses source;
#elif defined(__APPLE__)
    static const MacProcesses source;
#elif defined(__HAIKU__)
    static const HaikuProcesses source;
#else
    static const LinuxProcesses source;
#endif

    return source;
}

} // namespace updraft::manage
