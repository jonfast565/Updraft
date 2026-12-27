// +--------------------------------------------------------------------------------------------------+
// | File:        ServiceSettings.h                                                                   |
// | Description: Keeps services running or stopped as the system settings say, in the old clients.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/SystemAccess.h"
#include "updraft/model/SystemPart.h"

#include <cstdio>
#include <string>

namespace updraft::legacy
{

class UPDRAFT_LEGACY_EXPORT ServiceSettings : public SystemPart
{
public:
    explicit ServiceSettings(const SystemAccess& access)
        : m_access(access)
    {}

    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;

private:
    std::string bring(const std::string& name, bool up, int start) const;
    const SystemAccess& m_access;
};

} // namespace updraft::legacy
