// +--------------------------------------------------------------------------------------------------+
// | File:        SystemdService.h                                                                    |
// | Description: Linux: a unit of systemd's, the system's or one person's.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/ServiceManager.h"

#include <string>

namespace updraft::agent
{

// Linux: a unit of systemd's, the system's or one person's.
class SystemdService : public ServiceManager
{
public:
    using ServiceManager::ServiceManager;

    std::string definition(const ServiceSpec& s) const override;
    std::string file(Scope scope) const override;
    Command start(Scope scope) const override;
    Command restart(Scope scope) const override;
    Command stop(Scope scope) const override;
    std::string howToStart(Scope scope) const override;

private:
    static constexpr const char* kUnit = "updraftd.service";

    static Command systemctl(Scope scope, Command words);
    static std::string unitArg(const std::string& a);
};

} // namespace updraft::agent
