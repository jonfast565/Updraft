// +--------------------------------------------------------------------------------------------------+
// | File:        WinSystemCalls.h                                                                    |
// | Description: Windows NT: the calls to query, reconfigure, start and stop services, looked up at  |
// |              run time.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtSystem.h"

#include <winsvc.h>

namespace updraft::win9x
{

struct WinSystemCalls
{
    static const WinSystemCalls* get()
    {
        static WinSystemCalls calls;
        static const bool there = NtSystem::version() > 0 && calls.load();

        return there ? &calls : nullptr;
    }

    decltype(::OpenSCManagerA)* manager = nullptr;
    decltype(::OpenServiceA)* open = nullptr;
    decltype(::QueryServiceStatus)* ask = nullptr;
    decltype(::QueryServiceConfigA)* config = nullptr;
    decltype(::ChangeServiceConfigA)* change = nullptr;
    decltype(::ControlService)* tell = nullptr;
    decltype(::StartServiceA)* start = nullptr;
    decltype(::CloseServiceHandle)* close = nullptr;

private:
    bool load();
};

} // namespace updraft::win9x
