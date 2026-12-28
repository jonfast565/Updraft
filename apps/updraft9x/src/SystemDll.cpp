#include "SystemDll.h"

#include "NtSystem.h"

#include <accctrl.h>
#include <cstdio>

namespace updraft::win9x
{

HMODULE SystemDll::load(const char* dll)
{
    const std::string path = NtSystem::systemFile(dll);

    return path.empty() ? nullptr : LoadLibraryA(path.c_str());
}

} // namespace updraft::win9x
