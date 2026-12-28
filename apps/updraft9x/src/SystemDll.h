// +--------------------------------------------------------------------------------------------------+
// | File:        SystemDll.h                                                                         |
// | Description: Functions of Windows' own DLLs that not every version has: looked up, never         |
// |              imported.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::win9x
{

// Functions of Windows' own DLLs that not every version has: looked up, never imported. The DLL is loaded from the
// system folder only, and stays loaded.
class SystemDll
{
public:
    // `F` is a function type; null where Windows does not have it.
    template <typename F>
    static F* find(const char* dll, const char* name)
    {
        const HMODULE module = load(dll);

        return module ? reinterpret_cast<F*>(reinterpret_cast<void*>(GetProcAddress(module, name))) : nullptr;
    }

    template <typename F>
    static bool find(F*& f, const char* dll, const char* name)
    {
        return (f = find<F>(dll, name)) != nullptr;
    }

private:
    static HMODULE load(const char* dll);
};

} // namespace updraft::win9x
