#include "WorkerHost.h"

#include "updraft/uds/Files.h"

#include <chrono>
#include <thread>

namespace updraft::agent
{

void WorkerHost::betweenOps()
{
    if (!pauseFlag || !pauseFlag->load() || cancelled())
    {
        return;
    }

    if (onHold)
    {
        onHold(true);
    }

    while (pauseFlag->load() && !cancelled())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    if (onHold)
    {
        onHold(false);
    }
}

} // namespace updraft::agent
