// +--------------------------------------------------------------------------------------------------+
// | File:        PreferencePart.h                                                                    |
// | Description: On a Mac, keeps a preference value as the fleet set it and can restore the earlier  |
// |              one.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/SystemHost.h"

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT PreferencePart : public SystemPart
{
public:
    explicit PreferencePart(SystemHost host)
        : m_host(std::move(host))
    {}

    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;

private:
    static base::Json wanted(const SystemItem& item);
    SystemHost m_host;
};

} // namespace updraft::agent
