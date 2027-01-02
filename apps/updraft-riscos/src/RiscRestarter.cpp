#include "RiscRestarter.h"

#include <kernel.h>
#include <swis.h>

namespace updraft::riscos
{

std::string RiscRestarter::restart()
{
    constexpr int kTellTasks = 1 << 3; // Message_Shutdown
    constexpr int kReset = 1 << 5;     // from Task Manager 1.36 on, which RISC OS 5.20 has
    const _kernel_oserror* error = _swix(TaskManager_Shutdown, _IN(0), kTellTasks | kReset);

    return error ? std::string(error->errmess) : std::string();
}

} // namespace updraft::riscos
