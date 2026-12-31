// +--------------------------------------------------------------------------------------------------+
// | File:        RegistryPart.h                                                                      |
// | Description: Windows: keeps registry values as the fleet set them and can restore the earlier    |
// |              ones.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/Export.h"
#include "updraft/machine_facts/WindowsHost.h"
#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemPart.h"

namespace updraft::agent
{

class UPDRAFT_MACHINE_CARE_EXPORT RegistryPart : public SystemPart
{
public:
    explicit RegistryPart(WindowsHost host)
        : m_host(std::move(host))
    {}

    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;

private:
    WindowsHost m_host;
};

} // namespace updraft::agent
