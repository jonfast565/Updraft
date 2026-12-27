// +--------------------------------------------------------------------------------------------------+
// | File:        MacFirewall.h                                                                       |
// | Description: On a Mac, keeps the system firewall on and can put it back.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/SystemHost.h"

#include <string>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT MacFirewall : public SystemPart
{
public:
    explicit MacFirewall(SystemHost host)
        : m_host(std::move(host))
    {}

    Seen look(const SystemItem&) override;
    Done apply(const SystemItem&, const base::Json& now) override;
    Done restore(const SystemItem&, const base::Json& before) override;

private:
    std::string cutOff() const;
    Done setTo(bool on) const;
    SystemHost m_host;
};

} // namespace updraft::agent
