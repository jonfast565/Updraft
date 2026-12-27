#include "CrashTrace.h"

#include "Tracer.h"

#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#endif

namespace updraft::test
{

#ifdef _WIN32
void CrashTrace::install()
{
    AddVectoredExceptionHandler(1, &Tracer::onException);
}

#else
void CrashTrace::install() {}
#endif

} // namespace updraft::test
