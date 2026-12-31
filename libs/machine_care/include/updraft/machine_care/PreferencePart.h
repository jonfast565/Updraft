// +--------------------------------------------------------------------------------------------------+
// | File:        PreferencePart.h                                                                    |
// | Description: On a Mac, keeps a preference value as the fleet set it and can restore the earlier  |
// |              one.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/Export.h"
#include "updraft/machine_facts/SystemHost.h"

namespace updraft::agent
{

class UPDRAFT_MACHINE_CARE_EXPORT PreferencePart : public SystemPart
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
