#include "Kept.h"

#include "KeeperHost.h"
#include "LastWords.h"
#include "Launch.h"
#include "NtFeatures.h"
#include "NtSystem.h"

#include <exception>

namespace updraft::win9x
{

bool Kept::works()
{
    return NtSystem::version() == 0;
}

legacy::KeeperMark Kept::mark(const std::string& folder)
{
    static KeeperHost host;

    return { host, folder };
}

// Nobody may be there to close what Windows says of a program that ended.
void Kept::begin(const std::string& folder)
{
    if (!works())
    {
        return;
    }

    s_folder = folder;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    std::set_terminate(&Kept::giveUp);
    mark(folder).runs();

    if (!FindWindowA(UPDRAFT_KEEPER_CLASS, nullptr))
    {
        Launch::open(folder, NtSystem::keeper());
    }
}

void Kept::end(const std::string& folder)
{
    if (works())
    {
        mark(folder).quit();
    }
}

void Kept::giveUp()
{
    mark(s_folder).fell(legacy::LastWords::why());
    ExitProcess(3);
}

} // namespace updraft::win9x
