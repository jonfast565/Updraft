// +--------------------------------------------------------------------------------------------------+
// | File:        ConfigReader.h                                                                      |
// | Description: The parser, one section per method.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/base/Json.h"
#include "updraft/base/Url.h"
#include "Value.h"

namespace updraft::agent
{

// The parser, one section per method. Each returns false with the reason in `m_error`.
class ConfigReader
{
public:
    explicit ConfigReader(const base::Json& o)
        : m_o(o)
    {}

    std::optional<AgentConfig> read(std::string* error);

private:
    bool fail(std::string m)
    {
        m_error = std::move(m);
        return false;
    }

    static bool validMode(const std::string& m) { return m == "auto" || m == "ask" || m == "download-only"; }

    bool scope();

    bool source();

    // true, false, or the transports the line may use: an older platform or a strict network may want fewer.
    static bool readLive(const base::Json& v, AgentConfig::Report* r);

    bool report();

    bool external();

    bool scripts();

    bool downloads();

    bool wake();

    bool collect();

    bool osPackages();

    bool osUpdates();

    bool vms();

    static bool serverOnly(const std::optional<base::Url>& url);
    bool proxmox(const base::Json& o);

    bool desktop();

    bool terminal();

    bool log()
    {
        m_c.log.level = Value::str(m_o["log"]["level"], m_c.log.level);
        return AgentConfig::Log::valid(m_c.log.level) || fail("log.level must be error, warning or info");
    }

    bool manage();
    bool files();

    bool selfService(const base::Json& o);

    // After schedules(): without a window of its own it keeps to the maintenance window.
    bool restart();

    bool vmImages(const base::Json& o);

    bool vmNetworks(const base::Json& o);

    bool vmLimits(const base::Json& o);

    bool netboot();

    bool nearby()
    {
        std::string why;

        return !m_o.contains("nearby") || NearbyConfig::read(m_o["nearby"], &m_c.nearby, &why) || fail(why);
    }

    bool policy();

    bool tuning();

    bool schedules();

    bool network();

    bool selfUpdate()
    {
        m_c.swapHelper = Value::str(m_o["swap_helper"]);
        m_c.selfRestartCommand = Value::strings(m_o["self_restart_command"]);
        m_c.selfStopCommand = Value::strings(m_o["self_stop_command"]);
        return true;
    }

    static bool validPatterns(const std::vector<std::string>& paths);

    bool isProduct(const std::string& name) const;

    bool products();

    bool product(const base::Json& p);

    // { "name": "vm-tools", "package": {"name": "open-vm-tools"}, "channel": "stable", "health_check": [...] }
    bool packageProduct(const base::Json& p, ProductConfig pc);

    const base::Json& m_o;
    AgentConfig m_c;
    std::string m_error;
};

} // namespace updraft::agent
