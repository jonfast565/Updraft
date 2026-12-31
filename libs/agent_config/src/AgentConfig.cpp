#include "updraft/agent_config/AgentConfig.h"

#include "ConfigReader.h"
#include "updraft/agent_config/WakeLine.h"
#include "updraft/base/Idn.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/bundle/OwnFile.h"
#include "updraft/certs/Certificate.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/fleet/Collect.h"
#include "updraft/fleet/Wake.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/vm_hosts/DiskImage.h"
#include "updraft/vm_hosts/HyperVHost.h"
#include "updraft/vm_hosts/ProxmoxHost.h"
#include "updraft/vm_hosts/QemuHost.h"
#include "updraft/vm_hosts/TartHost.h"
#include "updraft/vm_hosts/VirtualBoxHost.h"

namespace updraft::agent
{

using base::Json;

// Anything but an object reads as an empty one (and then fails for what is missing).
std::optional<AgentConfig> AgentConfig::fromJson(std::string_view json, std::string* error)
{
    std::string why;
    const auto doc = Json::parse(json, &why);

    if (!doc)
    {
        if (error)
        {
            *error = "config is not valid JSON: " + why;
        }

        return std::nullopt;
    }

    const Json root = doc->isObject() ? *doc : Json(Json::Object{});

    return ConfigReader(root).read(error);
}

std::vector<std::string> AgentConfig::audiences() const
{
    std::vector<std::string> all = hostGroups;

    all.insert(all.end(), categories.begin(), categories.end());
    return all;
}

} // namespace updraft::agent
