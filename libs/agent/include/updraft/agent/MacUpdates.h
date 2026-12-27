// +--------------------------------------------------------------------------------------------------+
// | File:        MacUpdates.h                                                                        |
// | Description: On a Mac, keeps the automatic software update settings as set.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/SystemHost.h"

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT MacUpdates : public SystemPart
{
public:
    explicit MacUpdates(SystemHost host)
        : m_host(std::move(host))
    {}

    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;
    bool same(const base::Json& a, const base::Json& b) const override;

private:
    static bool on(const char* key, const base::Json& value);
    SystemHost m_host;
};

} // namespace updraft::agent
