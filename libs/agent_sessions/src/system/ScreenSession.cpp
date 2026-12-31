#include "ScreenSession.h"

#include "HaikuScreen.h"
#include "LinuxScreen.h"
#include "MacScreen.h"
#include "updraft/base/Process.h"
#include "WindowsScreen.h"

namespace updraft::agent
{

const ScreenSession& ScreenSession::here()
{
#if defined(_WIN32)
    static const WindowsScreen session;
#elif defined(__APPLE__)
    static const MacScreen session;
#elif defined(__HAIKU__)
    static const HaikuScreen session;
#else
    static const LinuxScreen session;
#endif

    return session;
}

std::string ScreenSession::open(const std::string& app, const std::vector<std::string>& args) const
{
    std::string why;

    return base::Process::startDetached(app, args, {}, &why) ? std::string() : why;
}

} // namespace updraft::agent
