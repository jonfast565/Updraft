#include "MacOSXRestarter.h"

#include <sys/wait.h>
#include <unistd.h>

#include <cstdlib>

namespace updraft::macosx
{

bool MacOSXRestarter::may() const
{
    return geteuid() == 0;
}

std::string MacOSXRestarter::restart()
{
    const int status = std::system("/sbin/shutdown -r now >/dev/null 2>&1 </dev/null");

    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? std::string() : std::string("shutdown refused");
}

} // namespace updraft::macosx
