#include "Api.h"

#include <windows.h>

namespace updraft::terminal
{

const Api& Api::get()
{
    static const Api api = []
    {
        Api a;
        const HMODULE k = GetModuleHandleW(L"kernel32.dll");
        a.create = reinterpret_cast<Create>(reinterpret_cast<void*>(GetProcAddress(k, "CreatePseudoConsole")));
        a.resize = reinterpret_cast<Resize>(reinterpret_cast<void*>(GetProcAddress(k, "ResizePseudoConsole")));
        a.close = reinterpret_cast<Close>(reinterpret_cast<void*>(GetProcAddress(k, "ClosePseudoConsole")));
        return a;
    }();
    return api;
}

} // namespace updraft::terminal
