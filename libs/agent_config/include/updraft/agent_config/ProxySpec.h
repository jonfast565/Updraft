// +--------------------------------------------------------------------------------------------------+
// | File:        ProxySpec.h                                                                         |
// | Description: An explicit proxy from the agent config: "http://host:3128", "https://host:8443"    |
// |              (HTTP CONNECT) or "socks5://host:1080"; credentials may be embedded                 |
// |              (percent-encoded).                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"
#include "updraft/model/InstallSchedule.h"
#include "updraft/model/MaintenanceWindow.h"

#include <optional>
#include <string>

namespace updraft::agent
{

// MaintenanceWindow and InstallSchedule live in the model library (a policy uses them too).
using updraft::InstallSchedule;

using updraft::MaintenanceWindow;

// An explicit proxy from the agent config: "http://host:3128", "https://host:8443" (HTTP CONNECT) or
// "socks5://host:1080"; credentials may be embedded (percent-encoded).
class UPDRAFT_AGENT_CONFIG_EXPORT ProxySpec
{
public:
    enum class Type
    {
        Http,
        Socks5
    };
    static std::optional<ProxySpec> parse(const std::string& url, std::string* error);

    Type type = Type::Http;
    std::string host;
    int port = 0;
    // decoded; secrets, never logged
    std::string user;
    std::string password;
};

} // namespace updraft::agent
