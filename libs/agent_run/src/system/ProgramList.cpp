#include "ProgramList.h"
#if defined(_WIN32)
#include "WindowsPrograms.h"
#elif defined(__APPLE__)
#include "MacPrograms.h"
#elif defined(__linux__)
#include "LinuxPrograms.h"
#endif

namespace updraft::agent
{

const ProgramList& ProgramList::here()
{
#if defined(_WIN32)
    static const WindowsPrograms list;
#elif defined(__APPLE__)
    static const MacPrograms list;
#elif defined(__linux__)
    static const LinuxPrograms list;
#else
    static const ProgramList list;
#endif

    return list;
}

} // namespace updraft::agent
