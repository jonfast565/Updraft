#include "KeeperTask.h"

#include "Desktop.h"
#include "RiscHost.h"
#include "Startup.h"
#include "Tasks.h"
#include "updraft/legacy/Keeper.h"
#include "updraft/legacy/KeeperMark.h"

#include <kernel.h>
#include <swis.h>

namespace updraft::riscos
{

void KeeperTask::open(const std::string& words)
{
    _swix(Wimp_StartTask, _IN(0), ("Run " + RiscHost::programFolder() + "." + words).c_str());
}

void KeeperTask::join()
{
    if (Tasks::another(Desktop::task(), kName) == 0)
    {
        open("Keep");
    }
}

int KeeperTask::run()
{
    if (!Desktop::startUnseen(kName).empty())
    {
        return 1;
    }

    if (Tasks::another(Desktop::task(), kName) == 0)
    {
        RiscHost host;
        const legacy::KeeperMark mark(host, RiscHost::programFolder());
        legacy::Keeper keeper;
        while (!Desktop::ends())
        {
            if (keeper.opens(Tasks::another(0) != 0, mark.read(), host.uptimeSeconds()))
            {
                open(std::string("!Run ") + Startup::kQuietly);
            }

            Desktop::poll(int(legacy::Keeper::kOften) * 100);
        }
    }

    Desktop::stop();
    return 0;
}

} // namespace updraft::riscos
