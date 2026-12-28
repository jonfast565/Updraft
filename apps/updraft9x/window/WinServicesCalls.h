// +--------------------------------------------------------------------------------------------------+
// | File:        WinServicesCalls.h                                                                  |
// | Description: Windows: the service manager calls the old client's window uses to list, start and  |
// |              stop services.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>
#include <winsvc.h>

namespace updraft::win9x
{

struct WinServicesCalls
{
    static const WinServicesCalls* get()
    {
        static WinServicesCalls calls;
        static const bool there = calls.load();

        return there ? &calls : nullptr;
    }

    decltype(::OpenSCManagerA)* manager = nullptr;
    decltype(::OpenServiceA)* open = nullptr;
    decltype(::QueryServiceStatus)* ask = nullptr;
    decltype(::ControlService)* tell = nullptr;
    decltype(::StartServiceA)* start = nullptr;
    decltype(::CloseServiceHandle)* close = nullptr;
    decltype(::EnumServicesStatusA)* list = nullptr;

private:
    bool load();
};

} // namespace updraft::win9x
