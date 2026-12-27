#include "CrashTrace.h"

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
namespace
{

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
    static void print(HANDLE self, void* address)
    {
        HMODULE module = nullptr;
        char path[MAX_PATH] = "?";

        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               static_cast<LPCSTR>(address), &module))
        {
            GetModuleFileNameA(module, path, MAX_PATH);
        }

        const char* slash = std::strrchr(path, '\\');
        alignas(SYMBOL_INFO) char room[sizeof(SYMBOL_INFO) + 512] = {};
        auto* symbol = reinterpret_cast<SYMBOL_INFO*>(room);
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = 511;
        DWORD64 past = 0;
        const bool named = SymFromAddr(self, reinterpret_cast<DWORD64>(address), &past, symbol);
        const auto offset = static_cast<char*>(address) - reinterpret_cast<char*>(module);
        std::fprintf(stderr, "  %s+0x%llx %.160s+0x%llx", slash ? slash + 1 : path,
                     static_cast<unsigned long long>(offset), named ? symbol->Name : "?",
                     static_cast<unsigned long long>(past));
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof line;
        DWORD column = 0;
        const bool placed = SymGetLineFromAddr64(self, reinterpret_cast<DWORD64>(address), &column,
                                                 &line); // only with debug information
        std::fprintf(stderr, placed ? " %s:%lu\n" : "\n", placed ? line.FileName : "", placed ? line.LineNumber : 0ul);
    }
};

} // namespace

void CrashTrace::install()
{
    AddVectoredExceptionHandler(1, &Tracer::onException);
}
#else
void CrashTrace::install() {}
#endif

} // namespace updraft::test
