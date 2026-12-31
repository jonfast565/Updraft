// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsService.h                                                                    |
// | Description: Windows: the Service Control Manager keeps the service, so there is no file.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/ServiceManager.h"

#include <string>

namespace updraft::agent
{

// Windows: the Service Control Manager keeps the service, so there is no file.
class WindowsService : public ServiceManager
{
public:
    using ServiceManager::ServiceManager;

    std::string definition(const ServiceSpec& s) const override; // the command line it is registered with

    Command restart(Scope) const override { return { "sc.exe", "start", "UpdraftAgent" }; }

    Command stopForUpdate(Scope) const override
    {
        return { "net.exe", "stop", "UpdraftAgent" }; // waits until it has stopped
    }
};

} // namespace updraft::agent
