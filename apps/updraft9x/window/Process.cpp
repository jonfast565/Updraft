#include "Process.h"

#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <psapi.h>
#include <tlhelp32.h>

namespace updraft::win9x
{

Process::Process(DWORD id)
{
    for (const DWORD rights :
         { DWORD(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ), DWORD(PROCESS_QUERY_INFORMATION), DWORD(0x1000) })
    {
        if (!m_h)
        {
            m_h = OpenProcess(rights, FALSE, id);
        }
    }
}

} // namespace updraft::win9x
