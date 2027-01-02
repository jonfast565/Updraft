#include "updraft/legacy/Programs.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Shelf.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Text;

bool Programs::ofWindows(std::string_view file)
{
    static constexpr std::string_view kTheirs[] =
    {
        "updraft", "updraft9x", "updraft3", "updrwin3", "updraftnt", "updinput", "updkeep", "updkeep3", "kernel32",
        "msgsrv32", "mprexe", "mmtask", "explorer", "progman", "systray", "taskman", "spool32", "rpcss", "ddhelp",
        "pstores", "winmgmt", "stmgr", "wmiexe", "system", "system idle process", "smss", "csrss", "winlogon",
        "wininit", "services", "lsass", "lsm", "svchost", "spoolsv", "nddeagnt", "userinit", "dwm", "taskhost",
        "taskhostex", "sihost", "conhost", "ntvdm", "wowexec"
    };

    std::string name = Text::lower(std::string(
        file.substr(file.find_last_of("\\/") == std::string_view::npos ? 0 : file.find_last_of("\\/") + 1)));

    if (const std::size_t dot = name.rfind('.'); dot != std::string::npos)
    {
        name.resize(dot);
    }

    return name.empty() || std::find(std::begin(kTheirs), std::end(kTheirs), name) != std::end(kTheirs);
}

} // namespace updraft::legacy
