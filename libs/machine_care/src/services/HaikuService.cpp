#include "HaikuService.h"

#include "updraft/uds/SystemRules.h"

#include <string>

namespace updraft::agent
{

std::string HaikuService::definition(const ServiceSpec& s) const
{
    return uds::SystemRules::haikuJob(kJob, { s.exePath, "--foreground", "--config", s.configPath }, false, nullptr);
}

std::string HaikuService::file(Scope scope) const
{
    return (scope == Scope::System ? std::string("/boot/system/settings") : account().home + "/config/settings") +
           "/launch/updraft";
}

} // namespace updraft::agent
