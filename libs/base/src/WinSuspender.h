// +--------------------------------------------------------------------------------------------------+
// | File:        WinSuspender.h                                                                      |
// | Description: Suspends whole processes with ntdll's NtSuspendProcess (what Process Explorer's     |
// |              Suspend uses; the documented alternative, SuspendThread on every thread, races with |
// |              threads being created) and resumes exactly the ones it suspended.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdlib>
#include <windows.h>
#include <shellapi.h>
#include <vector>

namespace updraft::base
{

// Suspends whole processes with ntdll's NtSuspendProcess (what Process Explorer's Suspend uses; the documented
// alternative, SuspendThread on every thread, races with threads being created) and resumes exactly the ones it
// suspended.
class WinSuspender
{
public:
    using NtCall = LONG(NTAPI*)(HANDLE);

    static NtCall call(const char* name)
    {
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");

        return ntdll ? reinterpret_cast<NtCall>(GetProcAddress(ntdll, name)) : nullptr;
    }

    static bool available() { return call("NtSuspendProcess") && call("NtResumeProcess"); }

    bool suspendAll(const std::vector<DWORD>& pids);

    void resumeAll();

private:
    std::vector<HANDLE> m_held;
};

} // namespace updraft::base
