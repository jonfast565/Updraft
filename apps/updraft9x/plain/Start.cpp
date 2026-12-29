// Where the program begins, before its C library is there. It runs as administrator out of the folder with downloads,
// and Windows would take a crtdll.dll that lies beside it: the others are known to Windows, this one is not. So
// late_crtdll.py takes it out of the list of what Windows loads, and here it is loaded by its full name.
#include <windows.h>

extern "C"
{
    // What late_crtdll.py writes down: one IMAGE_IMPORT_DESCRIPTOR. Volatile, so that the compiler reads it.
    extern const volatile DWORD updraft_late_import[5];
    const volatile DWORD updraft_late_import[5] = { 1, 1, 1, 1, 1 };

    void WinMainCRTStartup();
    void updraft_start();
}

void updraft_start()
{
    static char path[MAX_PATH + 16];
    auto* const base = reinterpret_cast<char*>(GetModuleHandleA(nullptr));
    const UINT size = GetSystemDirectoryA(path, MAX_PATH);

    lstrcatA(path, "\\crtdll.dll");

    const HMODULE library = size && size < MAX_PATH ? LoadLibraryA(path) : nullptr;

    auto* names = reinterpret_cast<const DWORD*>(base + updraft_late_import[0]);
    auto* places = reinterpret_cast<FARPROC*>(base + updraft_late_import[4]);
    for (; library && *names; ++names, ++places)
    {
        *places = GetProcAddress(library, base + *names + 2); // after its number
        if (!*places)
        {
            ExitProcess(1);
        }
    }

    if (!library)
    {
        ExitProcess(1);
    }

    WinMainCRTStartup();
}
