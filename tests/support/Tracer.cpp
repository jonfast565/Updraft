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
void Tracer::print(HANDLE self, void* address)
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

    std::fprintf(stderr, "  %s+0x%llx %.160s+0x%llx", slash ? slash + 1 : path, static_cast<unsigned long long>(offset),
                 named ? symbol->Name : "?", static_cast<unsigned long long>(past));

    IMAGEHLP_LINE64 line{};
    line.SizeOfStruct = sizeof line;
    DWORD column = 0;
    const bool placed = SymGetLineFromAddr64(self, reinterpret_cast<DWORD64>(address), &column,
                                             &line); // only with debug information

    std::fprintf(stderr, placed ? " %s:%lu\n" : "\n", placed ? line.FileName : "", placed ? line.LineNumber : 0ul);
}

#endif

} // namespace updraft::test
