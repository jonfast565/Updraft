#include "Api.h"

#include <windows.h>

namespace updraft::terminal
{

const Api& Api::get()
{
    static const Api api = []
    {
        Api otherApi;
        const HMODULE moduleHandleW = GetModuleHandleW(L"kernel32.dll");
        otherApi.create =
            reinterpret_cast<Create>(reinterpret_cast<void*>(GetProcAddress(moduleHandleW, "CreatePseudoConsole")));
        otherApi.resize =
            reinterpret_cast<Resize>(reinterpret_cast<void*>(GetProcAddress(moduleHandleW, "ResizePseudoConsole")));
        otherApi.close =
            reinterpret_cast<Close>(reinterpret_cast<void*>(GetProcAddress(moduleHandleW, "ClosePseudoConsole")));

        return otherApi;
    }();

    return api;
}

} // namespace updraft::terminal
