#include "WindowsShell.h"

namespace updraft::uds
{

#if !(defined(UPDRAFT_WINDOWS_SUPPORT) && defined(_WIN32))
void WindowsShell::broadcastEnvironmentChange() {}

void WindowsShell::notifyAssociationsChanged() {}

bool WindowsShell::writeShortcut(const std::string&, const std::string&, const std::string&, const std::string&,
                                 const std::string&, const std::string&, std::string* err)
{
    if (err)
    {
        *err = "Windows shortcuts need a build with UPDRAFT_WINDOWS_SUPPORT=ON on Windows";
    }

    return false;
}

#endif

} // namespace updraft::uds
