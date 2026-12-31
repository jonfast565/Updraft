// +--------------------------------------------------------------------------------------------------+
// | File:        HaikuService.h                                                                      |
// | Description: Haiku: a job of its launch_daemon, which reads its jobs only when the computer      |
// |              starts.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/ServiceManager.h"

#include <string>

namespace updraft::agent
{

// Haiku: a job of its launch_daemon, which reads its jobs only when the computer starts.
class HaikuService : public ServiceManager
{
public:
    using ServiceManager::ServiceManager;

    std::string definition(const ServiceSpec& s) const override;
    std::string file(Scope scope) const override;

    Command restart(Scope) const override { return { "/bin/launch_roster", "restart", kJob }; }

    std::string howToStart(Scope) const override { return "it runs from the next restart of this computer"; }

private:
    static constexpr const char* kJob = "x-vnd.updraft-agent";
};

} // namespace updraft::agent
