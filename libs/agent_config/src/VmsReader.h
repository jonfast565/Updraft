// +--------------------------------------------------------------------------------------------------+
// | File:        VmsReader.h                                                                         |
// | Description: What the settings file says of virtual machines: the section "vms", with the        |
// |              Proxmox server and the build pools.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Json.h"
#include "updraft/base/Url.h"

#include <optional>
#include <string>

namespace updraft::agent
{

// What the settings file says of virtual machines: the section "vms", with the Proxmox server and the build pools.
class VmsReader
{
public:
    VmsReader(const base::Json& all, AgentConfig* to)
        : m_all(all),
          m_c(*to)
    {}

    bool read(); // false with the reason in problem()

    const std::string& problem() const { return m_error; }

private:
    bool fail(std::string m)
    {
        m_error = std::move(m);
        return false;
    }

    static bool serverOnly(const std::optional<base::Url>& url);
    bool proxmox(const base::Json& o);
    bool pools(const base::Json& vms);
    bool vmImages(const base::Json& o);
    bool vmNetworks(const base::Json& o);
    bool vmLimits(const base::Json& o);

    const base::Json& m_all;
    AgentConfig& m_c;
    std::string m_error;
};

} // namespace updraft::agent
