// +--------------------------------------------------------------------------------------------------+
// | File:        Services.h                                                                          |
// | Description: Windows NT: the calls to create, run and remove a service, looked up while the      |
// |              program runs.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtFeatures.h"
#include "NtSystem.h"

namespace updraft::win9x
{

struct Services
{
    static const Services* get()
    {
        static Services services;
        static const bool there = UPDRAFT_NT_SERVICE && NtSystem::version() > 0 && services.load();

        return there ? &services : nullptr;
    }

    decltype(::OpenSCManagerA)* manager = nullptr;
    decltype(::CreateServiceA)* create = nullptr;
    decltype(::OpenServiceA)* open = nullptr;
    decltype(::StartServiceA)* start = nullptr;
    decltype(::ControlService)* tell = nullptr;
    decltype(::DeleteService)* erase = nullptr;
    decltype(::CloseServiceHandle)* close = nullptr;
    decltype(::StartServiceCtrlDispatcherA)* serve = nullptr;
    decltype(::RegisterServiceCtrlHandlerA)* listen = nullptr;
    decltype(::SetServiceStatus)* report = nullptr;

private:
    bool load();
};

} // namespace updraft::win9x
