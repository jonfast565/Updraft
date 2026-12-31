#include "ProcessSource.h"

#include "HaikuProcesses.h"
#include "LinuxProcesses.h"
#include "MacProcesses.h"
#include "WindowsProcesses.h"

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
