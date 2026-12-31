#include "RestartTool.h"
#ifdef _WIN32
#include "WindowsRestart.h"
#else
#include "LinuxRestart.h"
#include "ShutdownRestart.h"
#endif

namespace updraft::agent
{

const RestartTool& RestartTool::here()
{
#if defined(_WIN32)
    static const WindowsRestart tool;
#elif defined(__APPLE__)
    static const ShutdownRestart tool({ "/sbin/shutdown", "-r", "now" });
#elif defined(__HAIKU__)
    static const ShutdownRestart tool({ "/bin/shutdown", "-r" });
#else
    static const LinuxRestart tool;
#endif

    return tool;
}

} // namespace updraft::agent
