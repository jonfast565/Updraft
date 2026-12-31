// +--------------------------------------------------------------------------------------------------+
// | File:        LaunchdService.h                                                                    |
// | Description: macOS: a LaunchDaemon, or a LaunchAgent of one person.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/ServiceManager.h"

#include <string>

namespace updraft::agent
{

// macOS: a LaunchDaemon, or a LaunchAgent of one person.
class LaunchdService : public ServiceManager
{
public:
    using ServiceManager::ServiceManager;

    static std::string label(Scope scope); // com.updraft.agent[.user]

    std::string definition(const ServiceSpec& s) const override;
    std::string file(Scope scope) const override;
    std::string log(Scope scope) const override;
    Command start(Scope scope) const override;
    Command restart(Scope scope) const override;
    Command stop(Scope scope) const override;
    std::string howToStart(Scope scope) const override;

private:
    std::string domain(Scope scope) const;
};

} // namespace updraft::agent
