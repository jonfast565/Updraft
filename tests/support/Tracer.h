// +--------------------------------------------------------------------------------------------------+
// | File:        Tracer.h                                                                            |
// | Description: Windows: prints where a test crashed, with the stack.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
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
class Tracer
{
public:
    static LONG CALLBACK onException(EXCEPTION_POINTERS* e)
    {
        const EXCEPTION_RECORD& r = *e->ExceptionRecord;

        if (r.ExceptionCode != EXCEPTION_ACCESS_VIOLATION && r.ExceptionCode != EXCEPTION_ILLEGAL_INSTRUCTION)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }

        static std::atomic<bool> told{ false };
        if (told.exchange(true))
        {
            return EXCEPTION_CONTINUE_SEARCH; // dbghelp is for one thread, and one stack is enough
        }

        const auto touched = r.NumberParameters > 1 ? static_cast<unsigned long long>(r.ExceptionInformation[1]) : 0ull;
        std::fprintf(stderr, "crash 0x%08lx on thread %lu, address 0x%llx\n", r.ExceptionCode, GetCurrentThreadId(),
                     touched);
        const HANDLE self = GetCurrentProcess();
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
        SymInitialize(self, nullptr, TRUE);
        print(self, r.ExceptionAddress);

        void* frames[48];
        const USHORT n = CaptureStackBackTrace(0, 48, frames, nullptr);
        for (USHORT i = 0; i < n; ++i)
        {
            print(self, frames[i]);
        }

        std::fflush(stderr);
        return EXCEPTION_CONTINUE_SEARCH;
    }

private:
    static void print(HANDLE self, void* address);
};

#endif

} // namespace updraft::test
