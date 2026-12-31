#include "ProcessHost.h"
#ifdef _WIN32
#include "ScmProcessHost.h"
#else
#include "PosixProcessHost.h"
#endif

using namespace updraft;

ProcessHost& ProcessHost::here()
{
#ifdef _WIN32
    static ScmProcessHost host;
#else
    static PosixProcessHost host;
#endif

    return host;
}
